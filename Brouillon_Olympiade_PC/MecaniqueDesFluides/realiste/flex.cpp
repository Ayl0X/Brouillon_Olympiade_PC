// =====================================================================================
//  flex.cpp  --  Simulation SPH 3D : apercu temps reel (SFML 3 + OpenGL 3.3) + capture video MP4
//
//  - conserve le moteur SPH et expose un compteur complet de voisins pour Phase 6
//  - ajoute : boite (pave droit) avec collisions, bloc de fluide initial, camera orbitale,
//             pas de temps fixe, enregistrement des positions image par image
//
//  A placer dans le meme dossier que MecaniqueDesFluides.cpp et flex_gl.h.
//  Edition de liens : sfml-window, sfml-system et opengl32 (sfml-graphics n'est plus necessaire).
//  Commandes :
//     souris gauche + deplacement : tourner     molette : zoom
//     Espace : pause     N : une image (en pause)     R : recommencer
//     E : demarrer / arreter la capture video MP4 (FFmpeg)     Echap : quitter
// =====================================================================================

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <SFML/Window.hpp>

// Memes inclusions (et meme ordre) que MecaniqueDesFluides.cpp
#include "Math.h"
#include "..\..\Constantes.h"
#include "..\..\RebondEtGravite\realiste\rebondCoef.h"
#include "MecaniqueDesFluides.h"
#include "flex_gl.h"      // apres les en-tetes du projet : il inclut windows.h via SFML/OpenGL.hpp

// Redeclarations sans danger (si le .h les contient deja, c'est simplement ignore)
extern std::vector<Vec3> positions;
extern std::vector<Vec3> velocites;
extern std::vector<int>  nbVoisins;
extern std::vector<int>  nbVoisinsComplets;
extern std::vector<float> densites;
extern float rayonDeLissage, masse, densiteCible, multiplicateurPression, viscosite;
void preparerNoyaux();
void pasDeSimulation(float deltaT);

namespace {

	constexpr float PI_F = 3.14159265358979f;

	// Le VBO est rempli directement depuis std::vector<Vec3> : il faut exactement 3 floats contigus.
	static_assert(sizeof(Vec3) == 3 * sizeof(float) && std::is_standard_layout_v<Vec3>,
		"Vec3 n'est pas 3 floats contigus : copier dans un tampon intermediaire avant l'envoi au GPU");

	// -------------------------------------------------------------------------------------
	//  Reglages (tout ce qu'on peut vouloir changer est ici)
	// -------------------------------------------------------------------------------------
	namespace Cfg {
		// Temps : une "image" de la video = 1/fps seconde simulee, decoupee en sousPas pas.
		constexpr float fps = 30.0f;
		constexpr int   sousPas = 8;                 // dt = 1/240 s pour la resolution accrue

		// Fluide
		constexpr float h = 0.125f;                  // resolution accrue : environ 74 360 particules SPH
		constexpr float rapportHSurEspacement = 3.0f;
		constexpr float espacement = h / rapportHSurEspacement;   // ecart entre particules au depart
		constexpr float rho0 = 1000.0f;              // densite visee (eau)
		constexpr float coefficientTensionSurface = 0.05f; // modele SPH Akinci, valeur prudente

		// Boite : pave droit, coin minimum a l'origine, le sol est le plan y = 0
		constexpr float boiteX = 5.0f, boiteY = 7.0f, boiteZ = 14.2f;

		// Bloc de fluide pose dans le coin x = 0 (type "rupture de barrage")
		// Avec h=0.125 et h/s=3, le bloc initial contient environ 929 040 particules.
		constexpr float blocX = 5.0f, blocY = 3.3f, blocZ = 4.1f;
		constexpr float jitter = 0.02f;              // decalage aleatoire, en fraction de l'espacement

		// Rayon physique du lissage de profondeur (metres)
		constexpr float rayonLissageMonde = 0.102f; // lissage monde plus large, avec filtre bilateral pour garder les interfaces

		// Difference de profondeur autorisee (metres)
		constexpr float sigmaProfondeur = 0.052f;    // tolere les petites bosses sans fusionner les couches distinctes

		// Rayon du lissage de l'epaisseur (pixels)
		constexpr float rayonLissageEpaisseurPixels = 4.0f;

		// Parois
		constexpr float restitution = 0.3f;          // 0 = colle, 1 = rebond parfait
		constexpr float frottementParoi = 0.05f;     // part de vitesse tangentielle perdue a chaque contact

		// Rendu de l'apercu
		constexpr float rayonRendu = 0.78f * espacement; // rendu brut/debug
		constexpr float rayonParticuleProfondeur = 0.10f; // Fluid ScreenSpace scene
		constexpr float rayonParticuleEpaisseur = 0.07f;  // Fluid ScreenSpace scene

		// Le shader Unity ajoute 0.1 par particule, pour une densite de spawn de
		// 600 particules/m3 (scene de reference : cube de 7 m, 59 particules/axe).
		// Notre grille C++ est plus serree : on adapte la contribution a l'espacement
		// pour conserver une epaisseur optique comparable par metre de fluide.
		constexpr float espacementReferenceFluidSim = 7.0f / 58.0f;
		constexpr float contributionEpaisseurReference = 0.1f;
		constexpr float contributionEpaisseur = contributionEpaisseurReference
			* (espacement / espacementReferenceFluidSim);

		// Environnement HDR (image Radiance equirectangulaire .hdr)
		constexpr const char* fichierSkyboxHDR = "skybox.hdr";
		// Gain lineaire de l'environnement : 0.18 assombrissait fortement le HDRI.
		// 1.0 correspond a une intensite neutre, proche des reglages d'environnement Unity.
		constexpr float intensiteSkyboxHDR = 1.0f;
		constexpr float rotationSkyboxHDR = 0.0f;       // radians autour de Y
		constexpr float expositionAffichage = 1.25f;    // exposition ACES legerement relevee

		// White-water : parametres du FluidSim.compute / Fluid Particles.unity.
		// Le taux et les plages sont ceux de la reference ; seuls les seuils de
		// voisinage sont convertis pour tenir compte de la grille SPH C++ plus dense.
		constexpr int   maxEffetsPhase6 = 1280000; // capacite de la scene Unity de reference
		constexpr float tauxSpawnPhase6 = 70.0f;
		constexpr float spawnFadeInStartPhase6 = 0.10f;
		constexpr float spawnFadeInDurationPhase6 = 0.75f;
		constexpr float trappedAirMinPhase6 = 5.0f;
		constexpr float trappedAirMaxPhase6 = 25.0f;
		constexpr float energieCinetiqueMinPhase6 = 15.0f;
		constexpr float energieCinetiqueMaxPhase6 = 80.0f;
		// Conversion mathematique des thresholds Unity vers notre lattice :
		// reference : spacing = 7/58, h=0.2 -> 18 voisins interieurs ;
		// C++ : spacing = h/3, h=0.125 -> 92 voisins interieurs.
		// ceil(5*92/18)=26 et ceil(15*92/18)=77.
		constexpr int   seuilVoisinsSprayPhase6 = 26;
		constexpr int   seuilVoisinsBullePhase6 = 77;
		constexpr float bubbleBuoyancyPhase6 = 1.4f; // valeur de Fluid Particles.unity
		constexpr float bubbleScalePhase6 = 0.30f;    // valeur de Fluid Particles.unity
		constexpr float bubbleScaleChangeSpeedPhase6 = 7.0f;
		constexpr float graviteEffets = 10.0f;
		constexpr float traineeSprayPhase6 = 0.04f;  // FluidSim.compute
		constexpr float collisionDampingWhitePhase6 = 0.10f;
		constexpr float dureeWhiteMinPhase6 = 5.0f;
		constexpr float dureeWhiteMaxPhase6 = 15.0f;
		constexpr float rayonRenduWhitePhase6 = 0.005f; // scale scene * 0.01, rayon du quad

		// Enregistrement
		constexpr int   framesMaxEnregistrement = 600;   // arret automatique (20 s a 30 fps)
		constexpr int   plafondVoisins = 192;            // = MAX_VOISINS de MecaniqueDesFluides.cpp
	}

	// -------------------------------------------------------------------------------------
	//  Petits outils vectoriels (independants de Math.h)
	// -------------------------------------------------------------------------------------
	struct V3 { float x, y, z; };
	inline V3    operator+(V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	inline V3    operator-(V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline V3    operator*(V3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
	inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline V3    cross(V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	inline V3    normaliser(V3 a) { const float l = std::sqrt(dot(a, a)); return l > 1e-12f ? a * (1.0f / l) : V3{ 0, 0, 0 }; }

	// -------------------------------------------------------------------------------------
	// PHASE 6 : portage CPU du systeme White Water de FluidSim.compute.
	// L'indicateur de trapped air est calcule dans la boucle de paires SPH de
	// MecaniqueDesFluides.cpp ; l'emission se produit a chaque sous-pas, puis
	// les particules sont classees / animees une fois par image.
	// -------------------------------------------------------------------------------------
	enum class TypeEffetPhase6 : std::uint32_t { Ecume = 0, Spray = 1, Bulle = 2 };
	struct ParticuleEffetPhase6 {
		V3 position{}, vitesse{};
		float vieRestante = 8.0f;
		float taille = Cfg::rayonRenduWhitePhase6;
		float echelle = (Cfg::bubbleScalePhase6 + 1.0f) * 0.5f;
		TypeEffetPhase6 type = TypeEffetPhase6::Spray;
	};

	std::vector<ParticuleEffetPhase6> effetsPhase6;
	std::uint32_t compteEffetsPhase6[3] = { 0, 0, 0 };
	float tempsEcoulePhase6 = 0.0f;

	inline float saturer01(float x) { return std::clamp(x, 0.0f, 1.0f); }
	inline float longueurPhase6(V3 v) { return std::sqrt(std::max(0.0f, dot(v, v))); }
	inline V3 normaliserPhase6(V3 v) {
		const float l = longueurPhase6(v);
		return l > 1.0e-8f ? v * (1.0f / l) : V3{0.0f, 0.0f, 0.0f};
	}
	inline V3 melangerPhase6(V3 a, V3 b, float t) { return a * (1.0f - t) + b * t; }
	inline float remap01Phase6(float value, float minValue, float maxValue) {
		return saturer01((value - minValue) / std::max(maxValue - minValue, 1.0e-6f));
	}

	// PCG identique a NextRandom / RandomValue dans FluidSim.compute.
	std::uint32_t nextRandomPhase6(std::uint32_t& state) {
		state = state * 747796405u + 2891336453u;
		std::uint32_t result = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
		return (result >> 22u) ^ result;
	}
	float randomValuePhase6(std::uint32_t& state) {
		return (float)nextRandomPhase6(state) / 4294967295.0f;
	}
	std::uint32_t bitsFloatPhase6(float value) {
		std::uint32_t bits = 0;
		std::memcpy(&bits, &value, sizeof(bits));
		return bits;
	}
	std::uint32_t initialRandomStatePhase6(V3 p, float simulationTime) {
		// Equivalent a dot(asuint(float4(pos, simTime)), uint4(...)) en HLSL,
		// avec l'arithmetique uint32 modulo 2^32.
		return bitsFloatPhase6(p.x) * 19349669u
			+ bitsFloatPhase6(p.y) * 83492837u
			+ bitsFloatPhase6(p.z) * 73856131u
			+ bitsFloatPhase6(simulationTime) * 4785773u;
	}
	int signePhase6(float x) { return (x > 0.0f) - (x < 0.0f); }
	V3 calculerOrthonormalPhase6(V3 direction) {
		const float a = (float)signePhase6((signePhase6(direction.x) + 0.5f) * (signePhase6(direction.z) + 0.5f));
		const float b = (float)signePhase6((signePhase6(direction.y) + 0.5f) * (signePhase6(direction.z) + 0.5f));
		return normaliserPhase6({ a * direction.z, b * direction.z,
			-a * direction.x - b * direction.y });
	}

	// Grille uniforme utilisee pour le comptage de voisins des white-water particles.
	// La taille de cellule vaut h ; les 27 cellules couvrent exactement le rayon h.
	constexpr float tailleCellulePhase6 = Cfg::h;
	constexpr int grilleXPhase6 = (int)(Cfg::boiteX / tailleCellulePhase6) + 1;
	constexpr int grilleYPhase6 = (int)(Cfg::boiteY / tailleCellulePhase6) + 1;
	constexpr int grilleZPhase6 = (int)(Cfg::boiteZ / tailleCellulePhase6) + 1;
	std::vector<std::vector<std::uint32_t>> grillePhase6(
		(size_t)grilleXPhase6 * grilleYPhase6 * grilleZPhase6);
	inline int indexCellulePhase6(int x, int y, int z) {
		return (z * grilleYPhase6 + y) * grilleXPhase6 + x;
	}
	inline void coordCellulePhase6(const Vec3& p, int& x, int& y, int& z) {
		x = std::clamp((int)std::floor(p.x / tailleCellulePhase6), 0, grilleXPhase6 - 1);
		y = std::clamp((int)std::floor(p.y / tailleCellulePhase6), 0, grilleYPhase6 - 1);
		z = std::clamp((int)std::floor(p.z / tailleCellulePhase6), 0, grilleZPhase6 - 1);
	}
	void construireGrillePhase6() {
		for (auto& cellule : grillePhase6) cellule.clear();
		const size_t n = std::min(positions.size(), velocites.size());
		for (std::uint32_t i = 0; i < (std::uint32_t)n; ++i) {
			const Vec3& p = positions[i];
			if (!(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z))) continue;
			int x, y, z; coordCellulePhase6(p, x, y, z);
			grillePhase6[(size_t)indexCellulePhase6(x, y, z)].push_back(i);
		}
	}
	float noyauPoly6Phase6(float distance) {
		const float h = Cfg::h;
		if (distance >= h) return 0.0f;
		const float h2 = h * h;
		const float v = h2 - distance * distance;
		const float h9 = h2 * h2 * h2 * h2 * h;
		const float scale = 315.0f / (64.0f * PI_F * h9);
		return v * v * v * scale;
	}

	// Correspond exactement a SmoothingKernelPoly6 + velocitySum/weightSum du compute shader.
	void echantillonnerVoisinsEffetPhase6(V3 p, int& neighbourCount, V3& velocitySum, float& weightSum) {
		neighbourCount = 0;
		velocitySum = {0.0f, 0.0f, 0.0f};
		weightSum = 0.0f;
		int cx, cy, cz;
		coordCellulePhase6(Vec3{p.x, p.y, p.z}, cx, cy, cz);
		for (int dz = -1; dz <= 1; ++dz)
			for (int dy = -1; dy <= 1; ++dy)
				for (int dx = -1; dx <= 1; ++dx) {
					const int gx = cx + dx, gy = cy + dy, gz = cz + dz;
					if (gx < 0 || gy < 0 || gz < 0 || gx >= grilleXPhase6 || gy >= grilleYPhase6 || gz >= grilleZPhase6) continue;
					for (std::uint32_t j : grillePhase6[(size_t)indexCellulePhase6(gx, gy, gz)]) {
						const float rx = positions[j].x - p.x;
						const float ry = positions[j].y - p.y;
						const float rz = positions[j].z - p.z;
						const float d2 = rx * rx + ry * ry + rz * rz;
						if (d2 >= Cfg::h * Cfg::h) continue;
						const float weight = noyauPoly6Phase6(std::sqrt(d2));
						const Vec3& v = velocites[j];
						velocitySum = velocitySum + V3{v.x, v.y, v.z} * weight;
						weightSum += weight;
						++neighbourCount;
					}
				}
	}

	TypeEffetPhase6 classerVoisinsEffetPhase6(int count) {
		// Meme partition relative que Unity (spray <= 5, bulles >= 15),
		// convertie a la population locale par rayon SPH (26 / 77).
		if (count <= Cfg::seuilVoisinsSprayPhase6) return TypeEffetPhase6::Spray;
		if (count >= Cfg::seuilVoisinsBullePhase6) return TypeEffetPhase6::Bulle;
		return TypeEffetPhase6::Ecume;
	}

	void initialiserEffetsPhase6() {
		effetsPhase6.clear();
		effetsPhase6.reserve(Cfg::maxEffetsPhase6);
		compteEffetsPhase6[0] = compteEffetsPhase6[1] = compteEffetsPhase6[2] = 0;
		tempsEcoulePhase6 = 0.0f;
	}

	// Emission portee directement du bloc "Handle spawning of white particles"
	// dans CalculatePressureForce. Appelee a chaque sous-pas SPH.
	void emettreWhiteWaterPhase6(float dt, float simulationTime) {
		const size_t n = std::min({positions.size(), velocites.size(),
			whiteAirVelocityDifference.size(), whiteAirKineticEnergy.size(), whiteAirPredictedPositions.size()});
		if (n == 0 || !(dt > 0.0f)) return;
		const float fadeInT = Cfg::spawnFadeInDurationPhase6 <= 0.0f ? 1.0f :
			saturer01((simulationTime - Cfg::spawnFadeInStartPhase6) / Cfg::spawnFadeInDurationPhase6);
		const float spawnRate = Cfg::tauxSpawnPhase6 * fadeInT * fadeInT;
		size_t totalSpawned = 0;
		float spawnFactorMax = 0.0f;

		for (size_t i = 0; i < n; ++i) {
			const V3 p{whiteAirPredictedPositions[i].x, whiteAirPredictedPositions[i].y, whiteAirPredictedPositions[i].z};
			const Vec3& vNewRef = velocites[i]; // vitesse apres pression, avant collision de paroi
			const V3 velocityNew{vNewRef.x, vNewRef.y, vNewRef.z};
			const float trappedAirFactor = spawnRate * remap01Phase6(whiteAirVelocityDifference[i],
				Cfg::trappedAirMinPhase6, Cfg::trappedAirMaxPhase6);
			const float kineticEnergyFactor = remap01Phase6(whiteAirKineticEnergy[i],
				Cfg::energieCinetiqueMinPhase6, Cfg::energieCinetiqueMaxPhase6);
			const float particleSpawnFactor = trappedAirFactor * kineticEnergyFactor * dt;
			spawnFactorMax = std::max(spawnFactorMax, particleSpawnFactor);
			int spawnCount = (int)std::floor(particleSpawnFactor);
			const float fractionalRemainder = particleSpawnFactor - (float)spawnCount;
			std::uint32_t rngState = initialRandomStatePhase6(p, simulationTime);
			if (randomValuePhase6(rngState) < fractionalRemainder) ++spawnCount;
			if (spawnCount <= 0) continue;
			const size_t remainingCapacity = Cfg::maxEffetsPhase6 > (int)effetsPhase6.size()
				? (size_t)(Cfg::maxEffetsPhase6 - (int)effetsPhase6.size()) : 0u;
			spawnCount = (int)std::min((size_t)spawnCount, remainingCapacity);
			if (spawnCount <= 0) continue;

			const V3 cylinderBase = p;
			const V3 cylinderTop = p + velocityNew * dt;
			V3 cylinderAxisA = calculerOrthonormalPhase6(velocityNew);
			if (longueurPhase6(cylinderAxisA) < 1.0e-6f) cylinderAxisA = {1.0f, 0.0f, 0.0f};
			V3 cylinderAxisB = normaliserPhase6(cross(cylinderAxisA, velocityNew));
			if (longueurPhase6(cylinderAxisB) < 1.0e-6f) cylinderAxisB = {0.0f, 0.0f, 1.0f};
			const float cylinderRadius = Cfg::h;

			for (int s = 0; s < spawnCount; ++s) {
				const float randomAngle = randomValuePhase6(rngState) * 2.0f * PI_F;
				const V3 offsetDir = cylinderAxisA * std::cos(randomAngle) + cylinderAxisB * std::sin(randomAngle);
				const V3 baseOffset = offsetDir * (std::sqrt(randomValuePhase6(rngState)) * cylinderRadius);
				const V3 spawnPosition = cylinderBase + baseOffset + (cylinderTop - cylinderBase) * randomValuePhase6(rngState);
				const float lifetime = Cfg::dureeWhiteMinPhase6
					+ (Cfg::dureeWhiteMaxPhase6 - Cfg::dureeWhiteMinPhase6) * randomValuePhase6(rngState);
				ParticuleEffetPhase6 particle;
				particle.position = spawnPosition;
				particle.vitesse = velocityNew + baseOffset; // terme exact du compute shader
				particle.vieRestante = lifetime;
				particle.taille = Cfg::rayonRenduWhitePhase6;
				particle.echelle = (Cfg::bubbleScalePhase6 + 1.0f) * 0.5f;
				particle.type = TypeEffetPhase6::Spray;
				effetsPhase6.push_back(particle);
				++compteEffetsPhase6[(unsigned int)particle.type];
				++totalSpawned;
			}
		}
		(void)spawnFactorMax;
		(void)totalSpawned;
	}

	void resoudreCollisionWhiteWaterPhase6(ParticuleEffetPhase6& particle) {
		auto resolveAxis = [](float& p, float& v, float lo, float hi) {
			if (p < lo) { p = lo; if (v < 0.0f) v *= -Cfg::collisionDampingWhitePhase6; }
			else if (p > hi) { p = hi; if (v > 0.0f) v *= -Cfg::collisionDampingWhitePhase6; }
		};
		resolveAxis(particle.position.x, particle.vitesse.x, 0.0f, Cfg::boiteX);
		resolveAxis(particle.position.y, particle.vitesse.y, 0.0f, Cfg::boiteY);
		resolveAxis(particle.position.z, particle.vitesse.z, 0.0f, Cfg::boiteZ);
	}

	// Port direct de UpdateWhiteParticles + WhiteParticlePrepareNextFrame.
	void mettreAJourEffetsPhase6(float dt) {
		if (!(dt > 0.0f) || !std::isfinite(dt) || effetsPhase6.empty()) return;
		construireGrillePhase6();
		for (ParticuleEffetPhase6& particle : effetsPhase6) {
			int neighbourCount = 0;
			V3 velocitySum{0.0f, 0.0f, 0.0f};
			float weightSum = 0.0f;
			echantillonnerVoisinsEffetPhase6(particle.position, neighbourCount, velocitySum, weightSum);
			const TypeEffetPhase6 previousType = particle.type;
			particle.type = classerVoisinsEffetPhase6(neighbourCount);
			if (previousType != particle.type) {
				--compteEffetsPhase6[(unsigned int)previousType];
				++compteEffetsPhase6[(unsigned int)particle.type];
			}
			const V3 averageFluidVelocity = weightSum > 1.0e-20f
				? velocitySum * (1.0f / weightSum) : particle.vitesse;

			if (particle.type == TypeEffetPhase6::Ecume) {
				// Foam : vitesse fixee a la moyenne ponderee du fluide, dissolution.
				particle.vitesse = averageFluidVelocity;
				particle.vieRestante -= dt;
			} else if (particle.type == TypeEffetPhase6::Bulle) {
				const V3 accelerationBuoyancy{0.0f, Cfg::graviteEffets * (Cfg::bubbleBuoyancyPhase6 - 1.0f), 0.0f};
				const V3 accelerationFluid = (averageFluidVelocity - particle.vitesse) * 3.0f;
				particle.vitesse = particle.vitesse + (accelerationBuoyancy + accelerationFluid) * dt;
			} else {
				// Spray : gravite + trainee quadratique de l'original.
				const float speed = longueurPhase6(particle.vitesse);
				const V3 drag = speed > 1.0e-8f
					? normaliserPhase6(particle.vitesse) * (-speed * speed * Cfg::traineeSprayPhase6)
					: V3{0.0f, 0.0f, 0.0f};
				particle.vitesse = particle.vitesse + (V3{0.0f, -Cfg::graviteEffets, 0.0f} + drag) * dt;
			}

			const float targetScale = particle.type == TypeEffetPhase6::Bulle ? Cfg::bubbleScalePhase6 : 1.0f;
			particle.echelle += (targetScale - particle.echelle) * std::clamp(dt * Cfg::bubbleScaleChangeSpeedPhase6, 0.0f, 1.0f);
			particle.position = particle.position + particle.vitesse * dt;
			resoudreCollisionWhiteWaterPhase6(particle);
		}

		// Compactage stable : les particules dont la duree restante est nulle sont retirees.
		for (size_t i = 0; i < effetsPhase6.size();) {
			const ParticuleEffetPhase6& particle = effetsPhase6[i];
			const bool invalid = !(std::isfinite(particle.position.x) && std::isfinite(particle.position.y)
				&& std::isfinite(particle.position.z) && std::isfinite(particle.vitesse.x)
				&& std::isfinite(particle.vitesse.y) && std::isfinite(particle.vitesse.z));
			if (particle.vieRestante <= 0.0f || invalid) {
				--compteEffetsPhase6[(unsigned int)particle.type];
				if (i + 1 != effetsPhase6.size()) effetsPhase6[i] = std::move(effetsPhase6.back());
				effetsPhase6.pop_back();
			} else ++i;
		}
	}

	// Layout 13 floats adapte a FoamRenderTest / BillboardFoam.shader :
	// position3, velocity3, material scale, type, alpha, lifetime/3, turbulence, seed, particle scale.
	// Le shader upstream dessine directement un billboard rond, sans masque floute.
	void construireBufferEffetsPhase6(std::vector<float>& buffer) {
		buffer.clear();
		buffer.reserve(effetsPhase6.size() * 13u);
		for (const ParticuleEffetPhase6& particle : effetsPhase6) {
			const float remaining01 = saturer01(particle.vieRestante / 3.0f);
			buffer.insert(buffer.end(), {
				particle.position.x, particle.position.y, particle.position.z,
				particle.vitesse.x, particle.vitesse.y, particle.vitesse.z,
				particle.taille, (float)particle.type, 1.0f, remaining01,
				0.0f, 0.0f, particle.echelle
			});
		}
	}

	// -------------------------------------------------------------------------------------
	//  Simulation : boite, initialisation, une image
	// -------------------------------------------------------------------------------------
	const V3 boiteMin{ 0.0f, 0.0f, 0.0f };
	const V3 boiteMax{ Cfg::boiteX, Cfg::boiteY, Cfg::boiteZ };

	// Densite (au sens de UpdateDensites) d'une particule au coeur d'un reseau cubique regulier.
	// Sert de densite cible : le bloc initial est alors exactement a l'equilibre, sans explosion.
	float densiteReseau(float h, float s, float m) {
		const float k = 15.0f / (2.0f * PI_F * std::pow(h, 5.0f));   // meme noyau que preparerNoyaux()
		const int R = (int)std::ceil(h / s);
		double somme = 0.0;
		for (int dz = -R; dz <= R; dz++)
			for (int dy = -R; dy <= R; dy++)
				for (int dx = -R; dx <= R; dx++) {
					const float d = s * std::sqrt((float)(dx * dx + dy * dy + dz * dz));
					if (d < h) { const float x = h - d; somme += k * x * x; }   // d = 0 : la particule elle-meme
				}
		return m * (float)somme;
	}

	inline void collisionAxe(float& p, float& vNormale, float& vT1, float& vT2, float bas, float haut) {
		if (p < bas) {
			p = bas;
			if (vNormale < 0.0f) {
				vNormale = -vNormale * Cfg::restitution;
				vT1 *= 1.0f - Cfg::frottementParoi;
				vT2 *= 1.0f - Cfg::frottementParoi;
			}
		}
		else if (p > haut) {
			p = haut;
			if (vNormale > 0.0f) {
				vNormale = -vNormale * Cfg::restitution;
				vT1 *= 1.0f - Cfg::frottementParoi;
				vT2 *= 1.0f - Cfg::frottementParoi;
			}
		}
	}

	// Collisions avec les 6 faces de la boite. Les particules s'arretent a une demi-espacement des parois.
	void appliquerBoite() {
		const int n = (int)positions.size();
		const float marge = 0.5f * Cfg::espacement;
		const V3 lo = boiteMin + V3{ marge, marge, marge };
		const V3 hi = boiteMax - V3{ marge, marge, marge };
		const Vec3 centre{ 0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), 0.5f * (lo.z + hi.z) };

#pragma omp parallel for schedule(static)
		for (int i = 0; i < n; i++) {
			Vec3& p = positions[i];
			Vec3& v = velocites[i];

			// Une seule valeur NaN fausserait toute la grille spatiale : on la neutralise.
			if (!(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
				std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z))) {
				p = centre;
				v = Vec3{ 0.0f, 0.0f, 0.0f };
				continue;
			}
			collisionAxe(p.x, v.x, v.y, v.z, lo.x, hi.x);
			collisionAxe(p.y, v.y, v.x, v.z, lo.y, hi.y);
			collisionAxe(p.z, v.z, v.x, v.y, lo.z, hi.z);
		}
	}

	void initialiserSimulation() {
		const float s = Cfg::espacement;

		rayonDeLissage = Cfg::h;
		coefficientTensionSurface = Cfg::coefficientTensionSurface;
		preparerNoyaux();                                  // recalcule les constantes des noyaux
		masse = Cfg::rho0 * s * s * s;                     // masse d'une particule = densite * volume
		densiteCible = densiteReseau(Cfg::h, s, masse);    // (ton .cpp met 1.0 par defaut)
		// multiplicateurPression et viscosite : valeurs de MecaniqueDesFluides.cpp conservees

		const int nx = (int)(Cfg::blocX / s), ny = (int)(Cfg::blocY / s), nz = (int)(Cfg::blocZ / s);
		const float z0 = 0.5f * (Cfg::boiteZ - nz * s);    // bloc centre en profondeur

		positions.clear();
		positions.reserve((size_t)nx * ny * nz);

		std::mt19937 rng(12345);                           // graine fixe : simulation reproductible
		std::uniform_real_distribution<float> U(-1.0f, 1.0f);
		const float j = Cfg::jitter * s;
		for (int k = 0; k < nz; k++)
			for (int jy = 0; jy < ny; jy++)
				for (int i = 0; i < nx; i++)
					positions.push_back(Vec3{ (i + 0.5f) * s + j * U(rng),
											  (jy + 0.5f) * s + j * U(rng),
											  z0 + (k + 0.5f) * s + j * U(rng) });
		velocites.assign(positions.size(), Vec3{ 0.0f, 0.0f, 0.0f });
		appliquerBoite();

		std::cout << "Particules : " << positions.size() << "  (" << nx << " x " << ny << " x " << nz << ")\n"
			<< "h = " << Cfg::h << "  espacement = " << s << "  masse = " << masse
			<< "  densiteCible = " << densiteCible << "\n"
			<< "Contribution epaisseur par particule = " << Cfg::contributionEpaisseur << "\n"
			<< "dt de simulation = 1/" << (Cfg::fps * Cfg::sousPas) << " s\n";
	}

	// Avance d'une image de video (1/fps seconde)
	void avancerUneImage() {
		const float dt = 1.0f / (Cfg::fps * Cfg::sousPas);
		for (int s = 0; s < Cfg::sousPas; s++) {
			tempsEcoulePhase6 += dt; // FluidSim.cs increment simTimer avant le kernel de pression
			pasDeSimulation(dt);
			emettreWhiteWaterPhase6(dt, tempsEcoulePhase6); // emission a chaque sous-pas SPH
			appliquerBoite();
		}
		// Le dernier pas SPH construit ses voisins sur les positions prédites.
		// Reconstruire une fois ici garantit que Phase 6 lit les voisins des
		// positions finales, après intégration et collisions de la boîte.
		UpdateSpatialLookup();
		construireVoisins();
		UpdateDensites(); // densites coherentes avec les positions finales, pour l'interpolation SPH de la Foam
	}

	// -------------------------------------------------------------------------------------
	//  Enregistrement video : capture du framebuffer final et encodage MP4 avec FFmpeg.
	//  Si FFmpeg n'est pas disponible, une sequence PPM et un script .bat sont conserves.
	// -------------------------------------------------------------------------------------
	struct Enregistrement {
		bool actif = false;
		int prochaine = 0;
		int largeur = 0, hauteur = 0;
		std::filesystem::path dossierImages;
		std::filesystem::path fichierVideo;
		FILE* encodeur = nullptr;
	} enreg;

	const std::filesystem::path dossierCache = "cache";

	std::string horodatageEnregistrement() {
		const std::time_t maintenant = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
		std::tm temps{};
	#if defined(_WIN32)
		localtime_s(&temps, &maintenant);
	#else
		localtime_r(&maintenant, &temps);
	#endif
		char texte[32]{};
		std::strftime(texte, sizeof texte, "%Y%m%d_%H%M%S", &temps);
		return texte;
	}

	bool ffmpegDisponible() {
	#if defined(_WIN32)
		return std::system("ffmpeg -version >NUL 2>&1") == 0;
	#else
		return std::system("ffmpeg -version >/dev/null 2>&1") == 0;
	#endif
	}

	std::string construireCommandeFFmpegFlux() {
		const std::string dimensions = std::to_string(enreg.largeur) + "x" + std::to_string(enreg.hauteur);
		const std::string sortie = std::filesystem::absolute(enreg.fichierVideo).string();
		std::string commande = "ffmpeg -y -hide_banner -nostats -loglevel error -f rawvideo -pixel_format rgb24 -video_size " +
			dimensions + " -framerate " + std::to_string((int)Cfg::fps) + " -i - -an -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p -movflags +faststart \"" + sortie + "\"";
	#if defined(_WIN32)
		commande += " 2>NUL";
	#else
		commande += " 2>/dev/null";
	#endif
		return commande;
	}

	std::string construireCommandeFFmpegImages() {
		const std::string entree = (std::filesystem::absolute(enreg.dossierImages) / "frame_%05d.ppm").string();
		const std::string sortie = std::filesystem::absolute(enreg.fichierVideo).string();
		return "ffmpeg -y -hide_banner -loglevel error -framerate " + std::to_string((int)Cfg::fps) +
			" -start_number 0 -i \"" + entree + "\" -an -c:v libx264 -preset veryfast -crf 18 -pix_fmt yuv420p -movflags +faststart \"" + sortie + "\"";
	}

	void creerScriptEncodage() {
		const std::filesystem::path script = enreg.dossierImages / "encoder_video.bat";
		std::ofstream f(script);
		if (!f) return;
		std::string commande = construireCommandeFFmpegImages();
		// Dans un .bat, %% transmet un % litteral a FFmpeg (motif %05d).
		for (size_t i = 0; (i = commande.find('%', i)) != std::string::npos; i += 2) commande.insert(i, "%");
		f << "@echo off\n" << commande << "\n"
			<< "if errorlevel 1 (echo Echec de l'encodage. Verifiez FFmpeg et les fichiers PPM.) else (echo Video creee : "
			<< std::filesystem::absolute(enreg.fichierVideo).string() << ")\n"
			<< "pause\n";
	}

	void demarrerEnregistrement(int largeur, int hauteur) {
		if (largeur <= 0 || hauteur <= 0) {
			std::cerr << "Enregistrement impossible : dimensions de fenetre invalides.\n";
			return;
		}
		std::filesystem::create_directories(dossierCache);
		const std::string horodatage = horodatageEnregistrement();
		enreg.largeur = largeur;
		enreg.hauteur = hauteur;
		enreg.prochaine = 0;
		enreg.dossierImages = dossierCache / ("frames_" + horodatage);
		enreg.fichierVideo = dossierCache / ("video_flex_" + horodatage + ".mp4");
		std::filesystem::create_directories(enreg.dossierImages);

		if (ffmpegDisponible()) {
	#if defined(_WIN32)
			enreg.encodeur = _popen(construireCommandeFFmpegFlux().c_str(), "wb");
	#else
			enreg.encodeur = popen(construireCommandeFFmpegFlux().c_str(), "w");
	#endif
		}
		enreg.actif = true;
		std::cout << "Enregistrement video demarre : " << enreg.fichierVideo.string()
			<< " (" << largeur << "x" << hauteur << " a " << (int)Cfg::fps << " fps, maximum "
			<< Cfg::framesMaxEnregistrement << " images).\n";
		if (enreg.encodeur) {
			std::cout << "Encodage MP4 H.264 en direct avec FFmpeg.\n";
		} else {
			std::cout << "FFmpeg introuvable ou impossible a demarrer : les images seront gardees dans "
				<< enreg.dossierImages.string() << ". Installe FFmpeg et lance encoder_video.bat pour creer le MP4.\n";
		}
	}

	bool capturerImageVideo() {
		if (!enreg.actif) return false;
		const size_t tailleLigne = (size_t)enreg.largeur * 3u;
		std::vector<unsigned char> pixels(tailleLigne * (size_t)enreg.hauteur);
		glReadBuffer(GL_BACK);
		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, enreg.largeur, enreg.hauteur, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

		if (enreg.encodeur) {
			// OpenGL retourne les lignes du bas vers le haut ; FFmpeg attend l'ordre haut -> bas.
			for (int y = enreg.hauteur - 1; y >= 0; --y) {
				const unsigned char* ligne = pixels.data() + (size_t)y * tailleLigne;
				if (std::fwrite(ligne, 1, tailleLigne, enreg.encodeur) != tailleLigne) return false;
			}
			if (std::fflush(enreg.encodeur) != 0) return false;
		} else {
			char nom[48];
			std::snprintf(nom, sizeof nom, "frame_%05d.ppm", enreg.prochaine);
			std::ofstream f(enreg.dossierImages / nom, std::ios::binary);
			if (!f) return false;
			f << "P6\n" << enreg.largeur << " " << enreg.hauteur << "\n255\n";
			for (int y = enreg.hauteur - 1; y >= 0; --y) {
				const unsigned char* ligne = pixels.data() + (size_t)y * tailleLigne;
				f.write(reinterpret_cast<const char*>(ligne), (std::streamsize)tailleLigne);
			}
			if (!f) return false;
		}
		++enreg.prochaine;
		return true;
	}

	void arreterEnregistrement() {
		if (!enreg.actif) return;
		enreg.actif = false;
		if (enreg.encodeur) {
			FILE* encodeur = enreg.encodeur;
			enreg.encodeur = nullptr;
	#if defined(_WIN32)
			const int resultat = _pclose(encodeur);
	#else
			const int resultat = pclose(encodeur);
	#endif
			if (resultat == 0) {
				std::error_code ec;
				std::filesystem::remove_all(enreg.dossierImages, ec); // pas de fichiers intermediaires en mode MP4 direct
				std::cout << "Video MP4 terminee : " << enreg.fichierVideo.string() << " (" << enreg.prochaine << " images).\n";
			} else {
				std::cerr << "FFmpeg a signale une erreur d'encodage. La sortie peut etre incomplete : "
					<< enreg.fichierVideo.string() << "\n";
			}
		} else {
			creerScriptEncodage();
			std::cout << "Capture terminee : " << enreg.prochaine << " images PPM dans "
				<< enreg.dossierImages.string() << ". Pour generer le MP4, installe FFmpeg puis lance encoder_video.bat.\n";
		}
	}

	// -------------------------------------------------------------------------------------
	//  Camera orbitale + projection 3D -> ecran (SFML ne fait que du 2D)
	// -------------------------------------------------------------------------------------
	struct Camera {
		float yaw = 0.7f, pitch = 0.35f, distance = 18.0f, fovDeg = 45.0f;
		V3 cible{ 0.5f * Cfg::blocX, 0.5f * Cfg::blocY, 0.5f * Cfg::boiteZ };
	};

	struct Projecteur {
		V3 pos{}, avant{}, droite{}, haut{};
		float f = 1.0f, cx = 0.0f, cy = 0.0f;

		Projecteur(const Camera& c, sf::Vector2u fenetre) {
			pos = c.cible + V3{ std::cos(c.pitch) * std::sin(c.yaw), std::sin(c.pitch), std::cos(c.pitch) * std::cos(c.yaw) } *c.distance;
			avant = normaliser(c.cible - pos);
			droite = normaliser(cross(avant, V3{ 0, 1, 0 }));
			haut = cross(droite, avant);
			cx = 0.5f * (float)fenetre.x;
			cy = 0.5f * (float)fenetre.y;
			f = cy / std::tan(0.5f * c.fovDeg * PI_F / 180.0f);   // focale en pixels
		}

		// false si le point est derriere la camera
		bool projeter(float x, float y, float z, float& sx, float& sy, float& profondeur) const {
			const V3 r{ x - pos.x, y - pos.y, z - pos.z };
			profondeur = dot(r, avant);
			if (profondeur < 0.05f) return false;
			sx = cx + dot(r, droite) / profondeur * f;
			sy = cy - dot(r, haut) / profondeur * f;
			return true;
		}
	};

	// Avertit si MAX_VOISINS est atteint (des paires de voisins seraient alors ignorees)
	void verifierVoisins() {
		static bool dejaAvertit = false;
		if (dejaAvertit) return;
		int maxi = 0;
		for (int v : nbVoisins) maxi = std::max(maxi, v);
		if (maxi >= Cfg::plafondVoisins) {
			dejaAvertit = true;
			std::cerr << "ATTENTION : une particule a atteint MAX_VOISINS (" << Cfg::plafondVoisins
				<< "). Augmente MAX_VOISINS dans MecaniqueDesFluides.cpp ou diminue rapportHSurEspacement.\n";
		}
	}

} // namespace

// =====================================================================================
int main() {
	initialiserSimulation();
	initialiserEffetsPhase6();
	std::cout << "Espace : pause | T : une image | R : reset\n"
		<< "D : profondeur | S : profondeur lissee | F : epaisseur | G : epaisseur lissee | N : normales\n"
		<< "B : environnement HDR | V : rendu brut | P : path tracing ON/OFF | M : effets Phase 6 | E : video MP4 | souris : camera\n";

	// Resolution du rendu (FBO). Independante de la fenetre : plus tard, le rendu hors ligne
	// pourra etre plus grand que ce qu'on affiche.
	constexpr unsigned LARGEUR = 1280u, HAUTEUR = 720u;

	// ---- Fenetre + contexte OpenGL 3.3 (sf::Window : pas de dessin 2D SFML, OpenGL pur)
	sf::ContextSettings reglages;
	reglages.depthBits = 24;
	reglages.majorVersion = 3;
	reglages.minorVersion = 3;
	sf::Window fenetre(sf::VideoMode({ LARGEUR, HAUTEUR }), "flex",
		sf::Style::Titlebar | sf::Style::Close, sf::State::Windowed, reglages);
	fenetre.setFramerateLimit((unsigned)Cfg::fps);

	const sf::ContextSettings obtenu = fenetre.getSettings();
	std::cout << "OpenGL demande 3.3, obtenu " << obtenu.majorVersion << "." << obtenu.minorVersion
		<< " | " << reinterpret_cast<const char*>(glGetString(GL_VERSION)) << "\n";

	if (!glx::charger()) { std::cerr << "Chargement des fonctions OpenGL impossible.\n"; return 1; }

	glx::CibleDeRendu cible;
	glx::CibleDeRendu carteProfondeur;
	glx::CibleDeRendu carteEpaisseur;
	glx::CibleDeRendu lissageTemp;
	glx::CibleDeRendu profondeurLisse;
	glx::CibleDeRendu epaisseurLisse;
	glx::CibleDeRendu normalesFluide;
	glx::CibleDeRendu foamParticules;
	glx::CibleDeRendu accumulation[2]; // ping-pong pour l'accumulation progressive
	glx::RenduParticules rendu;

	// Rendu normal
	if (!cible.creer((int)LARGEUR, (int)HAUTEUR)) return 1;
	// Carte de profondeur : RGBA32F
	if (!carteProfondeur.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Carte d'epaisseur : RGBA32F
	if (!carteEpaisseur.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Texture intermediaire
	if (!lissageTemp.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Profondeur lissee
	if (!profondeurLisse.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Epaisseur lissee
	if (!epaisseurLisse.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Normales du fluide
	if (!normalesFluide.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Texture RGBA32F de white particles, avec profondeur, comme le rendu Unity.
	if (!foamParticules.creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	// Accumulation HDR : RGBA32F pour ne pas ecreter les hautes lumieres du soleil HDR.
	if (!accumulation[0].creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;
	if (!accumulation[1].creer((int)LARGEUR, (int)HAUTEUR, glx::kRgba32f, GL_RGBA, GL_FLOAT)) return 1;

	// Rendu des particules : rayon, boite, etc.
	if (!rendu.initialiser(boiteMin.x, boiteMin.y, boiteMin.z, boiteMax.x, boiteMax.y, boiteMax.z)) return 1;

	// Charger le fragment shader Phase 4 depuis le fichier place dans le repertoire de travail.
	std::ifstream fichierPathTracer("pathTracer_flex.fs", std::ios::binary);
	if (!fichierPathTracer) {
		std::cerr << "Impossible d'ouvrir pathTracer_flex.fs .\n";
		return 1;
	}
	const std::string sourcePathTracer((std::istreambuf_iterator<char>(fichierPathTracer)), std::istreambuf_iterator<char>());
	if (!rendu.initialiserPathTracer(sourcePathTracer)) return 1;

	// Charger l'environnement HDR. Si le fichier est absent, le programme continue
	// avec un ciel procedural bleu/gris ; place un Radiance .hdr a cote de l'executable.
	glx::TextureHDR skyboxHDR;
	const bool skyboxHDRDisponible = skyboxHDR.charger(Cfg::fichierSkyboxHDR);
	if (!skyboxHDRDisponible) {
		std::cerr << "Environnement HDR desactive : ajoute " << Cfg::fichierSkyboxHDR
			<< " (panorama equirectangulaire Radiance .hdr) dans le repertoire de travail.\n";
	}
	bool skyboxHDRActive = skyboxHDRDisponible;

	Camera camera;
	bool continuer = true;
	bool pause = false, pasUnique = false;
	bool afficherCarteProfondeur = false;
	bool afficherCarteEpaisseur = false;
	bool afficherProfondeurLisse = false;
	bool afficherEpaisseurLisse = false;
	bool afficherNormales = false;
	bool afficherRenduBrut = false;                   // V : affichage du rendu particules sans Phase 4
	bool pathTracingActif = true;                     // P : activer/desactiver le path tracing
	bool afficherEffetsPhase6 = true;                 // M : ecume, spray et bulles
	bool positionsAEnvoyer = true;                    // vrai des que les positions ont change
	std::vector<float> bufferEffetsPhase6;
	int indexAccumulation = 0;
	int echantillonsAccumules = 0;
	bool accumulationAReinitialiser = true;
	constexpr int maxEchantillonsAccumules = 512;
	constexpr int echantillonsPathTracingParImageSimulee = 100;
	int numeroImage = 0;
	float msSimulation = 0.0f;
	sf::Clock horloge;
	float fpsAffiche = 0.0f;
	sf::Vector2i sourisPrecedente = sf::Mouse::getPosition(fenetre);

	while (continuer) {
		// ---- Evenements
		while (const std::optional evenement = fenetre.pollEvent()) {
			if (evenement->is<sf::Event::Closed>()) {
				continuer = false;
			}
			else if (const auto* touche = evenement->getIf<sf::Event::KeyPressed>()) {
				switch (touche->code) {
				case sf::Keyboard::Key::Escape: continuer = false; break;
				case sf::Keyboard::Key::Space:  pause = !pause; break;
				case sf::Keyboard::Key::T:      if (pause) pasUnique = true; break;
				case sf::Keyboard::Key::R:
					if (enreg.actif) arreterEnregistrement();
					initialiserSimulation();
					initialiserEffetsPhase6();
					numeroImage = 0;
					positionsAEnvoyer = true;
					accumulationAReinitialiser = true;
					break;
				case sf::Keyboard::Key::E:
					if (enreg.actif) arreterEnregistrement();
					else demarrerEnregistrement((int)fenetre.getSize().x, (int)fenetre.getSize().y);
					break;

					// Affichage des cartes de profondeur / epaisseur / lissage
				case sf::Keyboard::Key::D: afficherCarteProfondeur = !afficherCarteProfondeur;
					afficherCarteEpaisseur = afficherProfondeurLisse = afficherEpaisseurLisse = false;
					break;
				case sf::Keyboard::Key::S: afficherProfondeurLisse = !afficherProfondeurLisse;
					afficherCarteProfondeur = afficherCarteEpaisseur = afficherEpaisseurLisse = false;
					break;
				case sf::Keyboard::Key::F: afficherCarteEpaisseur = !afficherCarteEpaisseur;
					afficherCarteProfondeur = afficherProfondeurLisse = afficherEpaisseurLisse = false;
					break;
				case sf::Keyboard::Key::G: afficherEpaisseurLisse = !afficherEpaisseurLisse;
					afficherCarteProfondeur = afficherProfondeurLisse = afficherCarteEpaisseur = false;
					break;
				case sf::Keyboard::Key::N: afficherNormales = !afficherNormales;
					afficherCarteProfondeur = afficherProfondeurLisse = afficherCarteEpaisseur = afficherEpaisseurLisse = false;
					break;
				case sf::Keyboard::Key::V: afficherRenduBrut = !afficherRenduBrut; break;
				case sf::Keyboard::Key::P:
					pathTracingActif = !pathTracingActif;
					accumulationAReinitialiser = true; // repartir a zero quand on reactive le path tracing
					break;
				case sf::Keyboard::Key::M: afficherEffetsPhase6 = !afficherEffetsPhase6; break;
				case sf::Keyboard::Key::B:
					if (skyboxHDRDisponible) {
						skyboxHDRActive = !skyboxHDRActive;
						accumulationAReinitialiser = true;
					}
					break;
				default: break;
				}
			}
			else if (const auto* molette = evenement->getIf<sf::Event::MouseWheelScrolled>()) {
				camera.distance = std::clamp(camera.distance * std::pow(0.9f, molette->delta), 0.75f, 80.0f);
				accumulationAReinitialiser = true;
			}
		}

		// ---- Camera (glisser avec le bouton gauche)
		const sf::Vector2i souris = sf::Mouse::getPosition(fenetre);
		if (fenetre.hasFocus() && sf::Mouse::isButtonPressed(sf::Mouse::Button::Left)) {
			const int dx = souris.x - sourisPrecedente.x;
			const int dy = souris.y - sourisPrecedente.y;
			if (dx != 0 || dy != 0) accumulationAReinitialiser = true;
			camera.yaw -= dx * 0.006f;
			camera.pitch = std::clamp(camera.pitch + dy * 0.006f, -1.5f, 1.5f);
		}
		sourisPrecedente = souris;

		// ---- Simulation : exactement 1 image de video par tour de boucle
		bool simulationAvanceeCetteImage = false;
		if (!pause || pasUnique) {
			simulationAvanceeCetteImage = true;
			pasUnique = false;
			const auto t0 = std::chrono::steady_clock::now();
			avancerUneImage();
			mettreAJourEffetsPhase6(1.0f / Cfg::fps);
			msSimulation = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
			numeroImage++;
			positionsAEnvoyer = true;
			accumulationAReinitialiser = true; // le fluide a change : l'ancien historique n'est plus valable
			if (numeroImage % 60 == 0) verifierVoisins();

		}

		// ---- CPU -> GPU : positions des particules dans le VBO
		if (positionsAEnvoyer) {
			rendu.envoyerPositions(reinterpret_cast<const float*>(positions.data()), positions.size());
			positionsAEnvoyer = false;
		}

		// ---- Camera -> parametres des shaders (meme base avant/droite/haut que le path tracer)
		const Projecteur proj(camera, sf::Vector2u{ LARGEUR, HAUTEUR });
		glx::ParametresCamera cam{};
		cam.pos[0] = proj.pos.x;       cam.pos[1] = proj.pos.y;       cam.pos[2] = proj.pos.z;
		cam.avant[0] = proj.avant.x;   cam.avant[1] = proj.avant.y;   cam.avant[2] = proj.avant.z;
		cam.droite[0] = proj.droite.x; cam.droite[1] = proj.droite.y; cam.droite[2] = proj.droite.z;
		cam.haut[0] = proj.haut.x;     cam.haut[1] = proj.haut.y;     cam.haut[2] = proj.haut.z;
		cam.fovDeg = camera.fovDeg;
		cam.aspect = (float)LARGEUR / (float)HAUTEUR;
		// Adapter le plan lointain au zoom de la camera. La scene tient dans cette distance avec ta boite actuelle.
		cam.loin = camera.distance + 7.0f;
		cam.hauteurPixels = (float)HAUTEUR;

		// Rendu des white particles comme dans FluidRenderTest.cs :
		// RGBA32F + depth buffer, billboards ronds, profondeur ecrite par ZTest/ZWrite.
		construireBufferEffetsPhase6(bufferEffetsPhase6);
		foamParticules.lierEtEffacer(0.0f, 1.0f, 0.0f, 0.0f);
		if (afficherEffetsPhase6 && !bufferEffetsPhase6.empty()) {
			rendu.dessinerFoamBuffer(cam, bufferEffetsPhase6.data(), bufferEffetsPhase6.size() / 13u);
		}

		// Rendu : FBO hors ecran, puis copie vers la fenetre
        // PASSE 1 : CARTE DE PROFONDEUR
		carteProfondeur.lierEtEffacer(10000000.0f, 10000000.0f, 10000000.0f);
		rendu.dessinerCarteProfondeur(cam, Cfg::rayonParticuleProfondeur);

		// PASSE 2 : CARTE D'EPAISSEUR
		carteEpaisseur.lierEtEffacer(0.0f, 0.0f, 0.0f);
		// Le depth buffer des billboards d'ecume occlut les contributions liquides derriere.
		rendu.copierProfondeur(foamParticules.fbo, carteEpaisseur.fbo, (int)LARGEUR, (int)HAUTEUR);
		rendu.dessinerCarteEpaisseur(cam, Cfg::rayonParticuleEpaisseur, Cfg::contributionEpaisseur);

		// Bilateral1D de la scene Fluid ScreenSpace 1 : 5 iterations,
		// WorldRadius=0.015, MaxScreenSpaceSize=32, Strength=0.45, DiffStrength=21.
		// Le depth brut sert de guide commun au lissage de depth et de thickness.
		GLuint sourceCourante = carteProfondeur.couleur;
		for (int iteration = 0; iteration < 5; ++iteration) {
			lissageTemp.lierEtEffacer(10000000.0f, 0.0f, 0.0f);
			rendu.lisserTexture(sourceCourante, carteProfondeur.couleur, cam, true);
			profondeurLisse.lierEtEffacer(10000000.0f, 0.0f, 0.0f);
			rendu.lisserTexture(lissageTemp.couleur, carteProfondeur.couleur, cam, false);
			sourceCourante = profondeurLisse.couleur;
		}

		GLuint epaisseurCourante = carteEpaisseur.couleur;
		for (int iteration = 0; iteration < 5; ++iteration) {
			lissageTemp.lierEtEffacer(0.0f, 0.0f, 0.0f);
			rendu.lisserTexture(epaisseurCourante, carteProfondeur.couleur, cam, true);
			epaisseurLisse.lierEtEffacer(0.0f, 0.0f, 0.0f);
			rendu.lisserTexture(lissageTemp.couleur, carteProfondeur.couleur, cam, false);
			epaisseurCourante = epaisseurLisse.couleur;
		}

		// PASSE 3 : RECONSTRUCTION DES NORMALES
		normalesFluide.lierEtEffacer(0.0f, 0.0f, 0.0f);
		rendu.calculerNormales(profondeurLisse.couleur, cam, (int)LARGEUR, (int)HAUTEUR);


		// Vue de controle : rendu particules + boite sans shading Phase 4 (touche V).
		cible.lierEtEffacer(0.07f, 0.08f, 0.10f);
		rendu.dessiner(cam, Cfg::rayonRendu);

		// PASSE 4 : SHADING GGX + Beer-Lambert + composition + accumulation.
		// En animation, on repart a 0 a chaque nouvel etat du fluide ; en pause, les echantillons s'accumulent.
		if (accumulationAReinitialiser) {
			indexAccumulation = 0;
			echantillonsAccumules = 0;
			accumulationAReinitialiser = false;
		}
		if (pathTracingActif && echantillonsAccumules < maxEchantillonsAccumules) {
			const int budgetCetteImage = simulationAvanceeCetteImage
				? echantillonsPathTracingParImageSimulee : 1;
			const int aCalculer = std::min(budgetCetteImage, maxEchantillonsAccumules - echantillonsAccumules);
			for (int sample = 0; sample < aCalculer; ++sample) {
				const int indexEcriture = 1 - indexAccumulation;
				accumulation[indexEcriture].lierEtEffacer(0.0f, 0.0f, 0.0f);
				rendu.dessinerPathTracer(
					cam, (int)LARGEUR, (int)HAUTEUR,
					profondeurLisse.couleur,
					epaisseurLisse.couleur,
					normalesFluide.couleur,
					foamParticules.couleur,
					accumulation[indexAccumulation].couleur,
					skyboxHDR.id, skyboxHDR.lodMax, skyboxHDRActive,
					Cfg::intensiteSkyboxHDR, Cfg::rotationSkyboxHDR,
					echantillonsAccumules
				);
				indexAccumulation = indexEcriture;
				++echantillonsAccumules;
			}
		}

		// AFFICHAGE
		if (afficherCarteProfondeur) { carteProfondeur.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y); }
		else if (afficherProfondeurLisse) { profondeurLisse.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y); }
		else if (afficherCarteEpaisseur) { carteEpaisseur.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y); }
		else if (afficherEpaisseurLisse) { epaisseurLisse.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y); }
		else if (afficherNormales) { normalesFluide.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y); }
		else if (afficherRenduBrut) {
			cible.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y);
		}
		else if (!pathTracingActif) {
			// Mode sans path tracing : affichage direct de billboards ronds (debug uniquement).
			cible.afficherSurFenetre((int)fenetre.getSize().x, (int)fenetre.getSize().y);
			if (afficherEffetsPhase6 && !bufferEffetsPhase6.empty())
				rendu.dessinerEffetsPhase6(cam, bufferEffetsPhase6.data(), bufferEffetsPhase6.size() / 13u,
					(int)fenetre.getSize().x, (int)fenetre.getSize().y);
		}
		else {
			rendu.afficherResultatHDR(
				accumulation[indexAccumulation].couleur, (int)LARGEUR, (int)HAUTEUR,
				(int)fenetre.getSize().x, (int)fenetre.getSize().y, Cfg::expositionAffichage
			);
		}

		// Capture le rendu complet (fluide, path tracing eventuel et effets Phase 6) avant le swap.
		if (enreg.actif) {
			if (!capturerImageVideo()) {
				std::cerr << "Erreur pendant la capture video ; fermeture de l'enregistrement.\n";
				arreterEnregistrement();
			} else if (enreg.prochaine >= Cfg::framesMaxEnregistrement) {
				std::cout << "Limite de duree atteinte.\n";
				arreterEnregistrement();
			}
		}
		fenetre.setTitle("flex | path tracing " + std::to_string(echantillonsAccumules) + " spp" +
			(simulationAvanceeCetteImage ? " | 100 spp/frame" : ""));
		fenetre.display();

		const float dtReel = horloge.restart().asSeconds();
		fpsAffiche = 0.9f * fpsAffiche + 0.1f * (dtReel > 0.0f ? 1.0f / dtReel : 0.0f);
		if (numeroImage % 10 == 0 || pause) {
			char titre[160];
			std::snprintf(titre, sizeof titre, "flex | %zu SPH | %zu mousse | %zu spray | %zu bulles | PT %s | image %d | %.0f fps%s%s",
				positions.size(), (size_t)compteEffetsPhase6[0], (size_t)compteEffetsPhase6[1], (size_t)compteEffetsPhase6[2],
				pathTracingActif ? "ON" : "OFF", numeroImage, fpsAffiche,
				pause ? " | PAUSE" : "", enreg.actif ? " | REC" : "");
			fenetre.setTitle(titre);
		}
	}

	// Finaliser automatiquement la video si l'utilisateur ferme la fenetre pendant REC.
	if (enreg.actif) arreterEnregistrement();

	// Liberer les objets OpenGL AVANT de fermer la fenetre (close() detruit le contexte)
	carteProfondeur.detruire();
	carteEpaisseur.detruire();
	lissageTemp.detruire();
	profondeurLisse.detruire();
	epaisseurLisse.detruire();
	normalesFluide.detruire();
	foamParticules.detruire();
	accumulation[0].detruire();
	accumulation[1].detruire();
	skyboxHDR.detruire();
	rendu.detruire();
	cible.detruire();
	fenetre.close();
	return 0;
}