// =====================================================================================
//  flex_gl.h  --  OpenGL 3.3 pour flex.cpp : chargeur de fonctions, shaders, FBO,
//                 rendu des particules en billboards (spheres "impostors").
//
//  A placer a cote de flex.cpp. Aucune dependance a Vec3 : on recoit des float* (x,y,z,x,y,z...).
//  Pas de GLEW/glad : les fonctions OpenGL > 1.1 sont chargees via sf::Context::getFunction.
// =====================================================================================
#pragma once

#include <SFML/Window.hpp>
#include <SFML/OpenGL.hpp>     // inclut windows.h + GL/gl.h (OpenGL 1.1 seulement sous Windows)

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace glx {

	// -------------------------------------------------------------------------------------
	//  1) Chargeur de fonctions OpenGL (> 1.1)
	//     X-macro : la liste est ecrite UNE fois, puis servira a declarer ET a charger.
	// -------------------------------------------------------------------------------------
#define GLX_FONCTIONS(X)                                                                          \
	X(void,   glGenBuffers,              (GLsizei, GLuint*))                                       \
	X(void,   glDeleteBuffers,           (GLsizei, const GLuint*))                                 \
	X(void,   glBindBuffer,              (GLenum, GLuint))                                         \
	X(void,   glBufferData,              (GLenum, std::ptrdiff_t, const void*, GLenum))            \
	X(void,   glBufferSubData,           (GLenum, std::ptrdiff_t, std::ptrdiff_t, const void*))    \
	X(void,   glGenVertexArrays,         (GLsizei, GLuint*))                                       \
	X(void,   glDeleteVertexArrays,      (GLsizei, const GLuint*))                                 \
	X(void,   glBindVertexArray,         (GLuint))                                                 \
	X(void,   glEnableVertexAttribArray, (GLuint))                                                 \
	X(void,   glVertexAttribPointer,     (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
	X(void,   glVertexAttribDivisor,     (GLuint, GLuint))                                         \
	X(void,   glDrawArraysInstanced,     (GLenum, GLint, GLsizei, GLsizei))                        \
	X(GLuint, glCreateShader,            (GLenum))                                                 \
	X(void,   glShaderSource,            (GLuint, GLsizei, const char* const*, const GLint*))      \
	X(void,   glCompileShader,           (GLuint))                                                 \
	X(void,   glGetShaderiv,             (GLuint, GLenum, GLint*))                                 \
	X(void,   glGetShaderInfoLog,        (GLuint, GLsizei, GLsizei*, char*))                       \
	X(void,   glDeleteShader,            (GLuint))                                                 \
	X(GLuint, glCreateProgram,           ())                                                       \
	X(void,   glAttachShader,            (GLuint, GLuint))                                         \
	X(void,   glLinkProgram,             (GLuint))                                                 \
	X(void,   glGetProgramiv,            (GLuint, GLenum, GLint*))                                 \
	X(void,   glGetProgramInfoLog,       (GLuint, GLsizei, GLsizei*, char*))                       \
	X(void,   glDeleteProgram,           (GLuint))                                                 \
	X(void,   glUseProgram,              (GLuint))                                                 \
	X(GLint,  glGetUniformLocation,      (GLuint, const char*))                                    \
	X(void,   glUniform1f,               (GLint, GLfloat))                                         \
	X(void,   glUniform3f,               (GLint, GLfloat, GLfloat, GLfloat))                       \
	X(void,   glGenFramebuffers,         (GLsizei, GLuint*))                                       \
	X(void,   glDeleteFramebuffers,      (GLsizei, const GLuint*))                                 \
	X(void,   glBindFramebuffer,         (GLenum, GLuint))                                         \
	X(void,   glFramebufferTexture2D,    (GLenum, GLenum, GLenum, GLuint, GLint))                  \
	X(GLenum, glCheckFramebufferStatus,  (GLenum))                                                 \
	X(void, glUniform1i, (GLint, GLint))                                                           \
	X(void, glUniform2f, (GLint, GLfloat, GLfloat))                                                \
	X(void, glUniform3fv, (GLint, GLsizei, const GLfloat*))                                         \
	X(void, glActiveTexture, (GLenum))                                                             \
	X(void, glGenerateMipmap, (GLenum))                                                            \
	X(void,   glBlitFramebuffer,         (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))

#define GLX_DECLARER(R, N, P) using PFN_##N = R (APIENTRY*) P; inline PFN_##N N = nullptr;
	GLX_FONCTIONS(GLX_DECLARER)
#undef GLX_DECLARER

		// Constantes absentes de gl.h (OpenGL 1.1). Prefixe k pour ne jamais entrer en conflit avec un glext.h.
		constexpr GLenum kArrayBuffer = 0x8892, kStreamDraw = 0x88E0, kStaticDraw = 0x88E4;
	constexpr GLenum kFragmentShader = 0x8B30, kVertexShader = 0x8B31;
	constexpr GLenum kCompileStatus = 0x8B81, kLinkStatus = 0x8B82, kInfoLogLength = 0x8B84;
	constexpr GLenum kFramebuffer = 0x8D40, kReadFramebuffer = 0x8CA8, kDrawFramebuffer = 0x8CA9;
	constexpr GLenum kColorAttachment0 = 0x8CE0, kDepthAttachment = 0x8D00, kFramebufferComplete = 0x8CD5;
	constexpr GLenum kRgba8 = 0x8058;
	constexpr GLenum kRgba16f = 0x881A;
	constexpr GLenum kRgba32f = 0x8814;
	constexpr GLenum kHalfFloat = 0x140B;
	constexpr GLenum kTexture0 = 0x84C0; // GL_TEXTURE0 ; les unites suivantes valent kTexture0 + n

	constexpr GLenum kDepthComponent24 = 0x81A6;
	constexpr GLenum kClampToEdge = 0x812F;
	constexpr GLenum kRepeat = 0x2901;
	constexpr GLenum kLinear = 0x2601;
	constexpr GLenum kLinearMipmapLinear = 0x2703;

	// Charge les fichiers Radiance RGBE classiques (.hdr), orientation panoramique -Y +X
	// et variantes +/-Y, +/-X. Les donnees sont converties en RGBA float lineaire.
	inline bool chargerRadianceHDR(
		const std::string& chemin,
		int& largeur,
		int& hauteur,
		std::vector<float>& pixelsRGBA)
	{
		std::ifstream f(chemin, std::ios::binary);
		if (!f) {
			std::cerr << "Skybox HDR introuvable : " << chemin << "\n";
			return false;
		}

		std::string ligne;
		if (!std::getline(f, ligne) ||
			(ligne.rfind("#?RADIANCE", 0) != 0 && ligne.rfind("#?RGBE", 0) != 0)) {
			std::cerr << "Format HDR invalide (signature Radiance absente) : " << chemin << "\n";
			return false;
		}

		bool formatRGBE = false;
		while (std::getline(f, ligne)) {
			if (!ligne.empty() && ligne.back() == '\r') ligne.pop_back();
			if (ligne.empty()) break;
			if (ligne == "FORMAT=32-bit_rle_rgbe") formatRGBE = true;
		}
		if (!formatRGBE) {
			std::cerr << "Le HDR doit etre au format FORMAT=32-bit_rle_rgbe : " << chemin << "\n";
			return false;
		}

		if (!std::getline(f, ligne)) return false;
		std::istringstream resolution(ligne);
		std::string signeY, signeX;
		int h = 0, w = 0;
		resolution >> signeY >> h >> signeX >> w;
		if (!resolution || (signeY != "-Y" && signeY != "+Y") ||
			(signeX != "+X" && signeX != "-X") || w <= 0 || h <= 0 ||
			w > 32767 || h > 32767) {
			std::cerr << "Resolution HDR non reconnue (attendu +/-Y hauteur +/-X largeur) : " << ligne << "\n";
			return false;
		}

		std::vector<unsigned char> rgbe((size_t)w * (size_t)h * 4u);
		std::vector<unsigned char> scanline((size_t)w * 4u);
		auto lireOctet = [&]() -> int { return f.get(); };

		for (int yFile = 0; yFile < h; ++yFile) {
			unsigned char premier[4]{};
			if (!f.read(reinterpret_cast<char*>(premier), 4)) {
				std::cerr << "HDR tronque pendant la lecture des scanlines.\n";
				return false;
			}

			const bool nouveauRLE = (w >= 8 && w <= 32767 && premier[0] == 2 && premier[1] == 2 &&
				(premier[2] & 0x80u) == 0 && (((int)premier[2] << 8) | premier[3]) == w);

			if (nouveauRLE) {
				for (int canal = 0; canal < 4; ++canal) {
					int x = 0;
					while (x < w) {
						const int code = lireOctet();
						if (code <= 0) {
							std::cerr << "Paquet RLE HDR invalide.\n";
							return false;
						}
						if (code > 128) {
							const int compte = code - 128;
							const int valeur = lireOctet();
							if (valeur < 0 || x + compte > w) return false;
							for (int i = 0; i < compte; ++i) scanline[(size_t)(x++) * 4u + (size_t)canal] = (unsigned char)valeur;
						}
						else {
							const int compte = code;
							if (x + compte > w) return false;
							for (int i = 0; i < compte; ++i) {
								const int valeur = lireOctet();
								if (valeur < 0) return false;
								scanline[(size_t)(x++) * 4u + (size_t)canal] = (unsigned char)valeur;
							}
						}
					}
				}
			}
			else {
				// Ancien flux RGBE non compresse (un pixel = quatre octets).
				std::copy(premier, premier + 4, scanline.begin());
				if (w > 1 && !f.read(reinterpret_cast<char*>(scanline.data() + 4), (std::streamsize)((size_t)(w - 1) * 4u))) return false;
			}

			const int yTex = (signeY == "-Y") ? yFile : (h - 1 - yFile);
			for (int xFile = 0; xFile < w; ++xFile) {
				const int xTex = (signeX == "+X") ? xFile : (w - 1 - xFile);
				for (int c = 0; c < 4; ++c)
					rgbe[((size_t)yTex * (size_t)w + (size_t)xTex) * 4u + (size_t)c] = scanline[(size_t)xFile * 4u + (size_t)c];
			}
		}

		pixelsRGBA.resize((size_t)w * (size_t)h * 4u);
		for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
			const unsigned char e = rgbe[i * 4u + 3u];
			if (e == 0) {
				pixelsRGBA[i * 4u + 0u] = 0.0f;
				pixelsRGBA[i * 4u + 1u] = 0.0f;
				pixelsRGBA[i * 4u + 2u] = 0.0f;
			}
			else {
				const float facteur = std::ldexp(1.0f, (int)e - (128 + 8));
				pixelsRGBA[i * 4u + 0u] = (float)rgbe[i * 4u + 0u] * facteur;
				pixelsRGBA[i * 4u + 1u] = (float)rgbe[i * 4u + 1u] * facteur;
				pixelsRGBA[i * 4u + 2u] = (float)rgbe[i * 4u + 2u] * facteur;
			}
			pixelsRGBA[i * 4u + 3u] = 1.0f;
		}

		largeur = w;
		hauteur = h;
		return true;
	}

	// Texture HDR equirectangulaire en 32 bits flottants (evite le debordement FP16 du soleil 27 EV) + mipmaps. Les mipmaps servent d'approximation de
	// prefiltrage pour eviter les reflets trop alias-es aux rugosites elevees.
	struct TextureHDR {
		GLuint id = 0;
		int largeur = 0, hauteur = 0;
		float lodMax = 0.0f;

		bool charger(const std::string& chemin) {
			std::vector<float> pixels;
			if (!chargerRadianceHDR(chemin, largeur, hauteur, pixels)) return false;
			if (id) detruire();
			while (glGetError() != GL_NO_ERROR) {} // ne pas confondre une ancienne erreur avec l'upload HDR
			glGenTextures(1, &id);
			if (!id) { std::cerr << "Creation de la texture HDR impossible.\n"; return false; }
			glBindTexture(GL_TEXTURE_2D, id);
			glTexImage2D(GL_TEXTURE_2D, 0, (GLint)kRgba32f, largeur, hauteur, 0, GL_RGBA, GL_FLOAT, pixels.data());
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)kRepeat);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)kClampToEdge);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)kLinear);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)kLinearMipmapLinear);
			glGenerateMipmap(GL_TEXTURE_2D);
			glBindTexture(GL_TEXTURE_2D, 0);
			lodMax = std::floor(std::log2((float)std::max(largeur, hauteur)));
			const GLenum erreur = glGetError();
			if (erreur != GL_NO_ERROR) {
				std::cerr << "Erreur OpenGL pendant le chargement HDR : 0x" << std::hex << erreur << std::dec << "\n";
				detruire();
				return false;
			}
			std::cout << "Skybox HDR chargee : " << chemin << " (" << largeur << "x" << hauteur << ")\n";
			return true;
		}

		void detruire() {
			if (id) glDeleteTextures(1, &id);
			id = 0;
			largeur = hauteur = 0;
			lodMax = 0.0f;
		}
	};

	// A appeler UNE fois, apres la creation de la fenetre (il faut un contexte OpenGL actif).
	inline bool charger() {
		bool ok = true;
#define GLX_CHARGER(R, N, P)                                                              \
	N = reinterpret_cast<PFN_##N>(sf::Context::getFunction(#N));                          \
	if (!N) { std::cerr << "Fonction OpenGL introuvable : " #N "\n"; ok = false; }
		GLX_FONCTIONS(GLX_CHARGER)
#undef GLX_CHARGER
			return ok;
	}

	// Affiche les erreurs OpenGL en attente (utile pour deboguer). Limite a quelques messages.
	inline void verifierErreurs(const char* contexte) {
		static int restant = 10;
		for (GLenum e = glGetError(); e != GL_NO_ERROR && restant > 0; e = glGetError(), restant--)
			std::cerr << "Erreur OpenGL 0x" << std::hex << e << std::dec << " apres : " << contexte << "\n";
	}

	// -------------------------------------------------------------------------------------
	//  2) Shaders : compilation + edition de liens, avec affichage du log en cas d'erreur
	// -------------------------------------------------------------------------------------
	inline GLuint compilerShader(GLenum type, const std::string& source, const char* nom) {
		const GLuint s = glCreateShader(type);
		const char* texte = source.c_str();
		glShaderSource(s, 1, &texte, nullptr);
		glCompileShader(s);
		GLint ok = 0;
		glGetShaderiv(s, kCompileStatus, &ok);
		if (!ok) {
			GLint n = 0; glGetShaderiv(s, kInfoLogLength, &n);
			std::string log((size_t)(n > 1 ? n : 1), '\0');
			glGetShaderInfoLog(s, (GLsizei)log.size(), nullptr, log.data());
			std::cerr << "--- Erreur de compilation (" << nom << ") ---\n" << log << "\n";
			glDeleteShader(s);
			return 0;
		}
		return s;
	}

	inline GLuint creerProgramme(const std::string& vs, const std::string& fs, const char* nom) {
		const GLuint v = compilerShader(kVertexShader, vs, nom);
		const GLuint f = compilerShader(kFragmentShader, fs, nom);
		if (!v || !f) return 0;
		const GLuint p = glCreateProgram();
		glAttachShader(p, v);
		glAttachShader(p, f);
		glLinkProgram(p);
		glDeleteShader(v);       // marques a supprimer : ils partiront avec le programme
		glDeleteShader(f);
		GLint ok = 0;
		glGetProgramiv(p, kLinkStatus, &ok);
		if (!ok) {
			GLint n = 0; glGetProgramiv(p, kInfoLogLength, &n);
			std::string log((size_t)(n > 1 ? n : 1), '\0');
			glGetProgramInfoLog(p, (GLsizei)log.size(), nullptr, log.data());
			std::cerr << "--- Erreur d'edition de liens (" << nom << ") ---\n" << log << "\n";
			glDeleteProgram(p);
			return 0;
		}
		return p;
	}

	// -------------------------------------------------------------------------------------
	//  3) FBO hors ecran : une texture couleur + une texture de PROFONDEUR (echantillonnable
	//     plus tard : c'est elle que l'etape "lissage de profondeur" lira).
	// -------------------------------------------------------------------------------------
	struct CibleDeRendu {
		GLuint fbo = 0, couleur = 0, profondeur = 0;
		int largeur = 0, hauteur = 0;

		bool creer(int w, int h, GLenum formatInterneCouleur = kRgba8, GLenum formatCouleur = GL_RGBA, GLenum typeCouleur = GL_UNSIGNED_BYTE) {
			largeur = w; hauteur = h;

			auto texture = [&](GLenum formatInterne, GLenum format, GLenum type) {
				GLuint t = 0;
				glGenTextures(1, &t);
				glBindTexture(GL_TEXTURE_2D, t);
				glTexImage2D(GL_TEXTURE_2D, 0, (GLint)formatInterne, w, h, 0, format, type, nullptr);
				// NEAREST obligatoire : le filtre par defaut utilise des mipmaps, que la texture n'a pas
				// -> texture "incomplete" -> echantillonnage noir dans un shader.
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)kLinear);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)kLinear);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, (GLint)kClampToEdge);
				glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, (GLint)kClampToEdge);
				return t;
				};
			couleur = texture(formatInterneCouleur, formatCouleur, typeCouleur);
			profondeur = texture(kDepthComponent24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT);

			glGenFramebuffers(1, &fbo);
			glBindFramebuffer(kFramebuffer, fbo);
			glFramebufferTexture2D(kFramebuffer, kColorAttachment0, GL_TEXTURE_2D, couleur, 0);
			glFramebufferTexture2D(kFramebuffer, kDepthAttachment, GL_TEXTURE_2D, profondeur, 0);
			const GLenum etat = glCheckFramebufferStatus(kFramebuffer);
			glBindFramebuffer(kFramebuffer, 0);
			if (etat != kFramebufferComplete) {
				std::cerr << "FBO incomplet : 0x" << std::hex << etat << std::dec << "\n";
				return false;
			}
			return true;
		}

		// Les prochains appels de dessin iront dans ce FBO ; on l'efface.
		void lierEtEffacer(float r, float g, float b, float a = 1.0f) const {
			glBindFramebuffer(kFramebuffer, fbo);
			glViewport(0, 0, largeur, hauteur);
			glClearColor(r, g, b, a);
			glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		}

		// Copie la texture couleur du FBO vers la fenetre (met a l'echelle si les tailles different).
		void afficherSurFenetre(int largeurFenetre, int hauteurFenetre) const {
			glBindFramebuffer(kReadFramebuffer, fbo);
			glBindFramebuffer(kDrawFramebuffer, 0);
			glBlitFramebuffer(0, 0, largeur, hauteur, 0, 0, largeurFenetre, hauteurFenetre, GL_COLOR_BUFFER_BIT, GL_LINEAR);
			glBindFramebuffer(kFramebuffer, 0);
		}

		void detruire() {
			if (fbo) glDeleteFramebuffers(1, &fbo);
			if (couleur) glDeleteTextures(1, &couleur);
			if (profondeur) glDeleteTextures(1, &profondeur);
			fbo = couleur = profondeur = 0;
		}
	};

	// -------------------------------------------------------------------------------------
	//  4) Camera envoyee aux shaders : meme convention que pathTracer.fs
	//     (position + base orthonormee avant / droite / haut + fov vertical)
	// -------------------------------------------------------------------------------------
	struct ParametresCamera {
		float pos[3], avant[3], droite[3], haut[3];
		float fovDeg = 45.0f, aspect = 16.0f / 9.0f;
		float proche = 0.05f, loin = 100.0f;
		float hauteurPixels = 720.0f; // hauteur du viewport qui recoit les billboards
	};

	// -------------------------------------------------------------------------------------
	//  5) Shaders GLSL 330
	// -------------------------------------------------------------------------------------
	// Bloc commun : passage monde -> repere camera ("vue") -> espace de decoupage (clip).
	// Repere vue : x = droite, y = haut, z = distance DEVANT la camera (positive).
	// Projection en perspective ecrite "a la main" (pas de matrice) :
	//     clip.x = x / (tan(fov/2) * aspect)     clip.y = y / tan(fov/2)
	//     clip.w = z                              clip.z = A*z + B   avec A=(f+n)/(f-n), B=-2fn/(f-n)
	// Apres la division par w : ndc.z = A + B/z  (profondeur OpenGL classique).
	static const char* kGlslCamera = R"(#version 330 core
uniform vec3  uCamPos;
uniform vec3  uCamAvant;
uniform vec3  uCamDroite;
uniform vec3  uCamHaut;
uniform float uTanDemiFov;
uniform float uAspect;
uniform float uProche;
uniform float uLoin;

float coefA() { return (uLoin + uProche) / (uLoin - uProche); }
float coefB() { return -2.0 * uLoin * uProche / (uLoin - uProche); }

vec3 versVue(vec3 p) {
    vec3 r = p - uCamPos;
    return vec3(dot(r, uCamDroite), dot(r, uCamHaut), dot(r, uCamAvant));
}
vec4 versClip(vec3 v) {
    return vec4(v.x / (uTanDemiFov * uAspect), v.y / uTanDemiFov, coefA() * v.z + coefB(), v.z);
}
)";

	// Particules : un quad (4 sommets) par particule, replique par instanciation.
	//  - location 0 : coin du quad (-1..1), identique pour toutes les instances
	//  - location 1 : centre de la particule, change a chaque instance (diviseur = 1)
	static const char* kVsParticule = R"(
layout(location = 0) in vec2 aCoin;
layout(location = 1) in vec3 aCentre;
uniform float uRayon;
uniform float uMinRadiusPixels;
uniform float uViewportHeight;
out vec2 vCoin;
flat out float vProfondeurCentre;
flat out vec3 vCentreVue;
flat out float vRayonEffectif;

void main() {
    vec3 v = versVue(aCentre);
    vProfondeurCentre = v.z;
    vCentreVue = v;
    vCoin = aCoin;
    // LOD en espace ecran : garde une empreinte minimale lorsque la camera recule.
    // La profondeur et l'epaisseur utilisent exactement le meme rayon effectif.
    float rayonMinEcran = v.z * (2.0 * uTanDemiFov * uMinRadiusPixels)
        / max(uViewportHeight, 1.0);
    vRayonEffectif = max(uRayon, rayonMinEcran);
    v.xy += aCoin * vRayonEffectif;
    gl_Position = versClip(v);
}
)";

	// Le quad est transforme en SPHERE : on rejette les pixels hors du disque, on reconstruit la
	// normale et la profondeur de la sphere, et on ecrit cette profondeur dans gl_FragDepth.
	// (Approximation classique : on traite le rayon de vue comme parallele a l'axe de la camera.)
	static const char* kFsParticule = R"(
in vec2 vCoin;
flat in float vProfondeurCentre;
flat in float vRayonEffectif;
out vec4 FragColor;

void main() {
    float d2 = dot(vCoin, vCoin);
    if (d2 > 1.0) discard;
    float zSphere = sqrt(1.0 - d2);                       // 0 au bord, 1 au centre

    // Normale en repere MONDE : vers la camera = -avant
    vec3 N = normalize(uCamDroite * vCoin.x + uCamHaut * vCoin.y - uCamAvant * zSphere);

    // Profondeur reelle du point de la sphere (plus proche que le centre)
    float z = vProfondeurCentre - zSphere * vRayonEffectif;
    gl_FragDepth = 0.5 * (coefA() + coefB() / z) + 0.5;

    // Eclairage de DEBUG (temporaire : sert juste a verifier la 3D)
    vec3  L = normalize(vec3(0.4, 1.0, 0.3));
    float diffus = max(dot(N, L), 0.0);
    FragColor = vec4(vec3(0.15, 0.45, 0.95) * (0.25 + 0.75 * diffus), 1.0);
}
)";

	static const char* kFsProfondeur = R"(
in vec2 vCoin;
flat in float vProfondeurCentre;
flat in vec3 vCentreVue;
flat in float vRayonEffectif;
out vec4 FragColor;

void main()
{
    float r2 = dot(vCoin, vCoin);
    if (r2 > 1.0) discard;

    float zSphere = sqrt(max(0.0, 1.0 - r2));
    float axialDepth = vProfondeurCentre - zSphere * vRayonEffectif;
    if (axialDepth <= uProche || axialDepth >= uLoin) discard;

    // Unity ParticleDepth.shader stocke une profondeur lineaire radiale (metres),
    // pas une profondeur normalisee entre near/far.
    vec3 billboardPointVue = vec3(vCentreVue.xy + vCoin * vRayonEffectif, vCentreVue.z);
    float cameraDistance = length(vec3(billboardPointVue.xy, billboardPointVue.z - zSphere * vRayonEffectif));

    gl_FragDepth = 0.5 * (coefA() + coefB() / axialDepth) + 0.5;
    FragColor = vec4(cameraDistance, 0.0, 0.0, 1.0);
}
)";

	static const char* kFsEpaisseur = R"(
in vec2 vCoin;
flat in float vProfondeurCentre;
flat in vec3 vCentreVue;
flat in float vRayonEffectif;
uniform float uContributionEpaisseur;
out vec4 FragColor;

void main()
{
    if (dot(vCoin, vCoin) >= 1.0) discard;
    // Meme accumulation additive que ParticleThickness.shader du depot.
    // La valeur est calibree par flex.cpp selon l'espacement de la grille C++.
    FragColor = vec4(uContributionEpaisseur, 0.0, 0.0, 0.0);
}
)";

	static const char* kVsLissage = R"(
#version 330 core

layout(location = 0) in vec2 aPosition;

void main()
{
    gl_Position = vec4(aPosition, 0.0, 1.0);
}
)";


	static const char* kFsLissage = R"(
#version 330 core
uniform sampler2D uSource;
uniform sampler2D uGuideDepth;
uniform vec2 uDirection;
uniform float uWorldRadius;
uniform float uStrength;
uniform float uDiffStrength;
uniform int uMaxScreenRadius;
uniform float uTanHalfFov;
uniform float uFallbackDepth;
out vec4 FragColor;

const float EMPTY_DEPTH = 10000000.0;

void main()
{
    ivec2 size = textureSize(uSource, 0);
    ivec2 p = ivec2(gl_FragCoord.xy);
    float centreValue = texelFetch(uSource, p, 0).r;
    float centreDepth = texelFetch(uGuideDepth, p, 0).r;

    if (centreDepth >= 1000.0) {
        FragColor = vec4(centreValue, centreValue, centreValue, 1.0);
        return;
    }

    float pixelWorld = 2.0 * max(centreDepth, 0.001) * uTanHalfFov / float(size.y);
    int radius = clamp(int(ceil(uWorldRadius / max(pixelWorld, 1e-6))), 1, uMaxScreenRadius);
    float sigma = max(1.0, float(radius) * 0.5);

    float sum = centreValue;
    float sumW = 1.0;
    for (int i = 1; i <= 32; ++i) {
        if (i > radius) break;
        for (int signDir = -1; signDir <= 1; signDir += 2) {
            ivec2 q = clamp(p + ivec2(uDirection * float(i * signDir)), ivec2(0), size - ivec2(1));
            float d = texelFetch(uGuideDepth, q, 0).r;
            if (d >= 1000.0) continue;
            float v = texelFetch(uSource, q, 0).r;
            float x = float(i) / sigma;
            float spatialW = exp(-0.5 * x * x);
            float depthW = exp(-abs(d - centreDepth) * uDiffStrength);
            float w = spatialW * depthW;
            sum += v * w;
            sumW += w;
        }
    }
    float filtered = sum / max(sumW, 1e-6);
    float result = mix(centreValue, filtered, clamp(uStrength, 0.0, 1.0));
    FragColor = vec4(result, result, result, 1.0);
}
)";

	static const char* kFsNormales = R"(
#version 330 core
uniform sampler2D uDepth;
uniform float uTanHalfFov;
uniform float uAspect;
uniform vec3 uCamForward;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
out vec4 FragColor;
const float EMPTY_DEPTH = 10000000.0;

vec3 viewPosition(vec2 uv, float radialDepth)
{
    vec2 ndc = uv * 2.0 - 1.0;
    vec3 ray = normalize(vec3(ndc.x * uAspect * uTanHalfFov,
                              ndc.y * uTanHalfFov, 1.0));
    return ray * radialDepth;
}
float readDepth(ivec2 p, ivec2 size)
{
    p = clamp(p, ivec2(0), size - ivec2(1));
    return texelFetch(uDepth, p, 0).r;
}
void main()
{
    ivec2 size = textureSize(uDepth, 0);
    ivec2 p = ivec2(gl_FragCoord.xy);
    float d = readDepth(p, size);
    if (d >= 1000.0) { FragColor = vec4(0.0); return; }

    vec2 texel = 1.0 / vec2(size);
    vec2 uv = (vec2(p) + 0.5) / vec2(size);
    vec3 centre = viewPosition(uv, d);

    float dxpD = readDepth(p + ivec2(1,0), size);
    float dxmD = readDepth(p + ivec2(-1,0), size);
    float dypD = readDepth(p + ivec2(0,1), size);
    float dymD = readDepth(p + ivec2(0,-1), size);

    vec3 dx = vec3(0.0);
    vec3 dy = vec3(0.0);
    if (dxpD < 1000.0) dx = viewPosition(uv + vec2(texel.x,0), dxpD) - centre;
    if (dxmD < 1000.0) {
        vec3 dx2 = centre - viewPosition(uv - vec2(texel.x,0), dxmD);
        if (dxpD >= 1000.0 || abs(dx2.z) < abs(dx.z)) dx = dx2;
    }
    if (dypD < 1000.0) dy = viewPosition(uv + vec2(0,texel.y), dypD) - centre;
    if (dymD < 1000.0) {
        vec3 dy2 = centre - viewPosition(uv - vec2(0,texel.y), dymD);
        if (dypD >= 1000.0 || abs(dy2.z) < abs(dy.z)) dy = dy2;
    }
    if (length(dx) < 1e-8 || length(dy) < 1e-8) { FragColor = vec4(0.0); return; }

    vec3 normalView = normalize(cross(dy, dx));
    vec3 normalWorld = normalize(uCamRight * normalView.x +
                                 uCamUp * normalView.y +
                                 uCamForward * normalView.z);
    FragColor = vec4(normalWorld, 1.0);
}
)";



	// Aretes de la boite
	static const char* kVsLigne = R"(
layout(location = 0) in vec3 aPosition;
void main() { gl_Position = versClip(versVue(aPosition)); }
)";
	static const char* kFsLigne = R"(
out vec4 FragColor;
void main() { FragColor = vec4(0.5, 0.5, 0.5, 1.0); }
)";

	// Conversion HDR lineaire -> affichage SDR (ACES + gamma), apres accumulation.
	static const char* kFsTonemap = R"(#version 330 core
uniform sampler2D uSource;
uniform vec2 uSourceSize;
uniform vec2 uOutputSize;
uniform float uExposure;
out vec4 FragColor;
vec3 aces(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}
void main() {
    ivec2 sourceSize = textureSize(uSource, 0);
    ivec2 p = ivec2(gl_FragCoord.xy * uSourceSize / max(uOutputSize, vec2(1.0)));
    p = clamp(p, ivec2(0), sourceSize - ivec2(1));
    // Bornes de securite avant ACES : evite inf/inf si une valeur HDR extreme arrive.
    vec3 hdr = clamp(texelFetch(uSource, p, 0).rgb * uExposure, vec3(0.0), vec3(1.0e10));
    vec3 mapped = aces(hdr);
    mapped = pow(max(mapped, vec3(0.0)), vec3(1.0 / 2.2));
    FragColor = vec4(mapped, 1.0);
}
)";


		// Port direct de BillboardFoam.shader : quad face camera, rond, sans masque floute.
		// Le rayon monde suit lifetime/3, scale de particule et vitesse [1,3] -> [0.6,1].
		static const char* kVsFoam = R"(
layout(location = 0) in vec2 aCoin;
layout(location = 1) in vec3 aCentre;
layout(location = 2) in vec3 aVitesse;
layout(location = 3) in float aTaille;
layout(location = 4) in float aType;
layout(location = 5) in float aAlpha;
layout(location = 6) in float aVieRestante01;
layout(location = 7) in float aTurbulence;
layout(location = 8) in float aGraine;
layout(location = 9) in float aEchelle;
out vec2 vCoin;
flat out float vDepthView;
void main() {
    vec3 v = versVue(aCentre);
    float speed = length(aVitesse);
    float velocityScale = mix(0.6, 1.0, clamp((speed - 1.0) / (3.0 - 1.0), 0.0, 1.0));
    float lifeScale = clamp(aVieRestante01, 0.0, 1.0);
    float particleRadius = aTaille * 2.0 * lifeScale * aEchelle * velocityScale;
    v.xy += aCoin * particleRadius;
    gl_Position = versClip(v);
    vCoin = aCoin;
    vDepthView = abs(v.z);
}
)";

		// Ecrit les memes canaux que BillboardFoam.shader : r=foam, g=depth buffer, b=linear view depth.
		static const char* kFsFoamBuffer = R"(#version 330 core
in vec2 vCoin;
flat in float vDepthView;
out vec4 FragColor;
void main() {
    if (dot(vCoin, vCoin) > 1.0) discard;
    FragColor = vec4(1.0, gl_FragCoord.z, vDepthView, 1.0);
}
)";

		// Fallback visuel uniquement lorsque le path tracing est desactive.
		static const char* kFsEffetsPhase6 = R"(#version 330 core
in vec2 vCoin;
out vec4 FragColor;
void main() {
    if (dot(vCoin, vCoin) > 1.0) discard;
    FragColor = vec4(0.96, 0.985, 1.0, 1.0);
}
)";

	// -------------------------------------------------------------------------------------
	//  6) Rendu des particules : VBO + VAO + programmes
	// -------------------------------------------------------------------------------------
	class RenduParticules {
	public:
		bool initialiser(float minX, float minY, float minZ, float maxX, float maxY, float maxZ) {
			progParticules = creerProgramme(std::string(kGlslCamera) + kVsParticule,
				std::string(kGlslCamera) + kFsParticule, "particules");
			progLignes = creerProgramme(std::string(kGlslCamera) + kVsLigne,
				std::string(kGlslCamera) + kFsLigne, "lignes");
			progProfondeur = creerProgramme(
				std::string(kGlslCamera) + kVsParticule,
				std::string(kGlslCamera) + kFsProfondeur, "carte_profondeur");
			progEpaisseur = creerProgramme(
				std::string(kGlslCamera) + kVsParticule,
				std::string(kGlslCamera) + kFsEpaisseur, "carte_epaisseur");
			progLissage = creerProgramme(kVsLissage,kFsLissage,"lissage");
			progNormales = creerProgramme(kVsLissage, kFsNormales, "normales");
			progTonemap = creerProgramme(kVsLissage, kFsTonemap, "tonemap_hdr");
			progFoamBuffer = creerProgramme(std::string(kGlslCamera) + kVsFoam, kFsFoamBuffer, "billboard_foam_buffer");
			progEffetsPhase6 = creerProgramme(std::string(kGlslCamera) + kVsFoam, kFsEffetsPhase6, "effets_phase6_debug");

			if (!progParticules || !progLignes || !progProfondeur || !progEpaisseur || !progLissage || !progNormales || !progTonemap || !progEffetsPhase6 || !progFoamBuffer) return false;

			// --- Particules : VAO = "cablage" des buffers vers les attributs du shader
			glGenVertexArrays(1, &vaoParticules);
			glBindVertexArray(vaoParticules);

			const float coins[8] = { -1, -1,   1, -1,   -1, 1,   1, 1 };   // TRIANGLE_STRIP : 2 triangles
			glGenBuffers(1, &vboCoins);
			glBindBuffer(kArrayBuffer, vboCoins);
			glBufferData(kArrayBuffer, sizeof coins, coins, kStaticDraw);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);

			glGenBuffers(1, &vboPositions);                                 // rempli par envoyerPositions()
			glBindBuffer(kArrayBuffer, vboPositions);
			glEnableVertexAttribArray(1);
			glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
			glVertexAttribDivisor(1, 1);                                    // 1 valeur par INSTANCE, pas par sommet

			// --- Phase 6 v2 : VAO des particules secondaires (13 floats par instance).
			glGenVertexArrays(1, &vaoEffetsPhase6);
			glBindVertexArray(vaoEffetsPhase6);
			glBindBuffer(kArrayBuffer, vboCoins);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
			glGenBuffers(1, &vboEffetsPhase6);
			glBindBuffer(kArrayBuffer, vboEffetsPhase6);
			glBufferData(kArrayBuffer, (std::ptrdiff_t)(13 * sizeof(float)), nullptr, kStreamDraw);
			const GLsizei strideEffet = 13 * (GLsizei)sizeof(float);
			const GLuint taillesAttributs[9] = { 3, 3, 1, 1, 1, 1, 1, 1, 1 };
			const std::size_t offsetsAttributs[9] = { 0, 3, 6, 7, 8, 9, 10, 11, 12 };
			for (GLuint a = 0; a < 9; ++a) {
				glEnableVertexAttribArray(a + 1);
				glVertexAttribPointer(a + 1, (GLint)taillesAttributs[a], GL_FLOAT, GL_FALSE,
					strideEffet, (const void*)(offsetsAttributs[a] * sizeof(float)));
				glVertexAttribDivisor(a + 1, 1);
			}

			// --- Quad : pour le rendu en ecran-plein (lissage de profondeur)

			const float quad[8] = {
				-1.0f, -1.0f,
				 1.0f, -1.0f,
				-1.0f,  1.0f,
				 1.0f,  1.0f
			};
			glGenVertexArrays(1, &vaoQuad);
			glBindVertexArray(vaoQuad);
			glGenBuffers(1, &vboQuad);
			glBindBuffer(kArrayBuffer, vboQuad);
			glBufferData(kArrayBuffer, sizeof quad, quad, kStaticDraw);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
			glBindVertexArray(0);
			glBindBuffer(kArrayBuffer, 0);

			// --- Boite : 12 aretes = 24 sommets
			float s[24 * 3];
			int k = 0;
			for (int a = 0; a < 8; a++)
				for (int bit = 0; bit < 3; bit++) {
					const int b = a ^ (1 << bit);
					if (b < a) continue;                                   // chaque arete une seule fois
					for (int m : { a, b }) {
						s[k++] = (m & 1) ? maxX : minX;
						s[k++] = (m & 2) ? maxY : minY;
						s[k++] = (m & 4) ? maxZ : minZ;
					}
				}
			glGenVertexArrays(1, &vaoBoite);
			glBindVertexArray(vaoBoite);
			glGenBuffers(1, &vboBoite);
			glBindBuffer(kArrayBuffer, vboBoite);
			glBufferData(kArrayBuffer, sizeof s, s, kStaticDraw);
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);

			glBindVertexArray(0);
			glBindBuffer(kArrayBuffer, 0);
			verifierErreurs("RenduParticules::initialiser");
			return true;
		}

		// Initialise le shader plein ecran de la Phase 4 avec le fragment shader externe.
		bool initialiserPathTracer(const std::string& fragmentSource) {
			progPathTracer = creerProgramme(kVsLissage, fragmentSource, "pathTracer_phase4");
			return progPathTracer != 0;
		}

		// xyz : n * 3 floats contigus (par ex. reinterpret_cast<const float*>(positions.data()))
		void envoyerPositions(const float* xyz, std::size_t n) {
			const std::ptrdiff_t octets = (std::ptrdiff_t)(n * 3 * sizeof(float));
			glBindBuffer(kArrayBuffer, vboPositions);
			if (n > capacite) {                                            // agrandir
				glBufferData(kArrayBuffer, octets, xyz, kStreamDraw);
				capacite = n;
			}
			else {
				// "orphaning" : on realloue le meme espace pour ne pas attendre que le GPU ait fini
				// de lire l'image precedente, puis on ecrit dedans.
				glBufferData(kArrayBuffer, (std::ptrdiff_t)(capacite * 3 * sizeof(float)), nullptr, kStreamDraw);
				glBufferSubData(kArrayBuffer, 0, octets, xyz);
			}
			glBindBuffer(kArrayBuffer, 0);
			nbParticules = n;
		}

		// A appeler quand le FBO de destination est deja lie (voir CibleDeRendu::lierEtEffacer)
		void dessiner(const ParametresCamera& c, float rayon) const {
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LESS);

			glUseProgram(progLignes);
			envoyerCamera(progLignes, c);
			glBindVertexArray(vaoBoite);
			glDrawArrays(GL_LINES, 0, 24);

			glUseProgram(progParticules);
			envoyerCamera(progParticules, c);
			glUniform1f(glGetUniformLocation(progParticules, "uRayon"), rayon);
			glUniform1f(glGetUniformLocation(progParticules, "uMinRadiusPixels"), 0.48f);
			glUniform1f(glGetUniformLocation(progParticules, "uViewportHeight"), c.hauteurPixels);
			glBindVertexArray(vaoParticules);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)nbParticules);

			glBindVertexArray(0);
			glUseProgram(0);
			verifierErreurs("RenduParticules::dessiner");
		}

		// Copie le depth attachment du FBO foam vers celui du FBO thickness,
		// comme le Blit/depth-copy de FluidRenderTest.cs.
		void copierProfondeur(GLuint fboSource, GLuint fboDestination, int largeur, int hauteur) const {
			glBindFramebuffer(kReadFramebuffer, fboSource);
			glBindFramebuffer(kDrawFramebuffer, fboDestination);
			glBlitFramebuffer(0, 0, largeur, hauteur, 0, 0, largeur, hauteur,
				GL_DEPTH_BUFFER_BIT, GL_NEAREST);
			glBindFramebuffer(kFramebuffer, fboDestination);
			glViewport(0, 0, largeur, hauteur);
		}

		void dessinerCarteProfondeur(const ParametresCamera& c, float rayon) const {

			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LESS);
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);

			glUseProgram(progProfondeur);
			envoyerCamera(progProfondeur, c);
			glUniform1f(glGetUniformLocation(progProfondeur, "uRayon"), rayon);
			glUniform1f(glGetUniformLocation(progProfondeur, "uMinRadiusPixels"), 0.0f);
			glUniform1f(glGetUniformLocation(progProfondeur, "uViewportHeight"), c.hauteurPixels);

			glBindVertexArray(vaoParticules);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,(GLsizei)nbParticules);

			glBindVertexArray(0);
			glUseProgram(0);
		}

		void dessinerCarteEpaisseur(const ParametresCamera& c, float rayon, float contributionEpaisseur) const {

			// Comme ParticleThickness.shader : ZTest LEqual, ZWrite Off, Blend One One.
			// La profondeur des white particles a ete copiee dans ce FBO juste avant.
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LEQUAL);
			glDepthMask(GL_FALSE);
			glEnable(GL_BLEND);
			glBlendFunc(GL_ONE, GL_ONE);

			glUseProgram(progEpaisseur);
			envoyerCamera(progEpaisseur, c);
			glUniform1f(glGetUniformLocation(progEpaisseur, "uRayon"), rayon);
			glUniform1f(glGetUniformLocation(progEpaisseur, "uContributionEpaisseur"), contributionEpaisseur);
			glUniform1f(glGetUniformLocation(progEpaisseur, "uMinRadiusPixels"), 0.0f);
			glUniform1f(glGetUniformLocation(progEpaisseur, "uViewportHeight"), c.hauteurPixels);

			glBindVertexArray(vaoParticules);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)nbParticules);

			glBindVertexArray(0);
			glUseProgram(0);

			// Restaurer les etats OpenGL
			glDisable(GL_BLEND);
			glDepthMask(GL_TRUE);
			glDepthFunc(GL_LESS);
			glEnable(GL_DEPTH_TEST);
		}

		void lisserTexture(GLuint textureSource, GLuint textureGuideDepth,
			const ParametresCamera& c, bool horizontal) const {
			glDisable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glUseProgram(progLissage);

			glActiveTexture(kTexture0);
			glBindTexture(GL_TEXTURE_2D, textureSource);
			glUniform1i(glGetUniformLocation(progLissage, "uSource"), 0);
			glActiveTexture(kTexture0 + 1);
			glBindTexture(GL_TEXTURE_2D, textureGuideDepth);
			glUniform1i(glGetUniformLocation(progLissage, "uGuideDepth"), 1);

			glUniform2f(glGetUniformLocation(progLissage, "uDirection"),
				horizontal ? 1.0f : 0.0f, horizontal ? 0.0f : 1.0f);
			glUniform1f(glGetUniformLocation(progLissage, "uWorldRadius"), 0.015f);
			glUniform1f(glGetUniformLocation(progLissage, "uStrength"), 0.45f);
			glUniform1f(glGetUniformLocation(progLissage, "uDiffStrength"), 21.0f);
			glUniform1i(glGetUniformLocation(progLissage, "uMaxScreenRadius"), 32);
			glUniform1f(glGetUniformLocation(progLissage, "uTanHalfFov"),
				std::tan(0.5f * c.fovDeg * 3.14159265f / 180.0f));
			glUniform1f(glGetUniformLocation(progLissage, "uFallbackDepth"), 10000000.0f);

			glBindVertexArray(vaoQuad);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindVertexArray(0);

			glActiveTexture(kTexture0 + 1); glBindTexture(GL_TEXTURE_2D, 0);
			glActiveTexture(kTexture0); glBindTexture(GL_TEXTURE_2D, 0);
			glUseProgram(0);
			glDepthMask(GL_TRUE);
			glEnable(GL_DEPTH_TEST);
		}

		void calculerNormales(
			GLuint textureProfondeur,
			const ParametresCamera& c,
			int largeur,
			int hauteur
		) const {
			glDisable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glUseProgram(progNormales);
			auto loc = [&](const char* n) { return glGetUniformLocation(progNormales, n); };
			glActiveTexture(kTexture0);
			glBindTexture(GL_TEXTURE_2D, textureProfondeur);
			glUniform1i(loc("uDepth"), 0);
			glUniform1f(loc("uTanHalfFov"), std::tan(0.5f * c.fovDeg * 3.14159265f / 180.0f));
			glUniform1f(loc("uAspect"), (float)largeur / (float)hauteur);
			glUniform3f(loc("uCamForward"), c.avant[0], c.avant[1], c.avant[2]);
			glUniform3f(loc("uCamRight"), c.droite[0], c.droite[1], c.droite[2]);
			glUniform3f(loc("uCamUp"), c.haut[0], c.haut[1], c.haut[2]);
			glBindVertexArray(vaoQuad);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindVertexArray(0);
			glBindTexture(GL_TEXTURE_2D, 0);
			glUseProgram(0);
			glDepthMask(GL_TRUE);
			glEnable(GL_DEPTH_TEST);
		}

		// Phase 4 : shading complet du fluide et de la scene sur un quad plein ecran.
		// Les trois textures fluides viennent des Phases 2 et 3 ; previousFrame vient
		// de l'autre cible du ping-pong d'accumulation.
		void dessinerPathTracer(
			const ParametresCamera& c,
			int largeur,
			int hauteur,
			GLuint textureProfondeur,
			GLuint textureEpaisseur,
			GLuint textureNormales,
			GLuint textureFoam,
			GLuint texturePrecedente,
			GLuint textureEnvironnement,
			float environnementLodMax,
			bool environnementActif,
			float environnementIntensite,
			float environnementRotation,
			int indiceEchantillon
		) const {
			glDisable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glUseProgram(progPathTracer);

			auto loc = [&](const char* nom) { return glGetUniformLocation(progPathTracer, nom); };

			// Resolution et camera : les vecteurs sont deja calcules par Projecteur dans flex.cpp.
			glUniform2f(loc("uResolution"), (float)largeur, (float)hauteur);
			glUniform3f(loc("uCameraPosition"), c.pos[0], c.pos[1], c.pos[2]);
			glUniform3f(loc("uCameraForward"), c.avant[0], c.avant[1], c.avant[2]);
			glUniform3f(loc("uCameraRight"), c.droite[0], c.droite[1], c.droite[2]);
			glUniform3f(loc("uCameraUp"), c.haut[0], c.haut[1], c.haut[2]);
			glUniform1f(loc("uFov"), c.fovDeg);
			glUniform1f(loc("uNear"), c.proche);
			glUniform1f(loc("uFar"), c.loin);


			glUniform1i(loc("uLightCount"), 0); // pas de fausses lumieres : eclairage venant du HDRI

			// Parametres optiques de l'eau : absorption en inverse de metres.
			glUniform1i(loc("uFluidEnabled"), 1);
			// Les coefficients source (2.12, 0.43, 0.30) * 2.24 sont conserves en ratio,
			// mais leur intensite est reduite a 50 % pour eviter une eau presque noire
			// avec notre integration d'epaisseur et le HDRI du projet C++.
			glUniform3f(loc("uFluidAbsorption"), 2.3744f, 0.4816f, 0.3360f);
			glUniform1f(loc("uFluidIor"), 1.333f);
			glUniform1f(loc("uFluidRoughness"), 0.12f);
			glUniform1f(loc("uRefractionMultiplier"), 9.15f);

			// Environnement HDR : equirectangulaire, intensite lineaire et rotation en radians.
			glUniform1i(loc("uEnvironmentEnabled"), environnementActif ? 1 : 0);
			glUniform1f(loc("uEnvironmentIntensity"), environnementIntensite);
			glUniform1f(loc("uEnvironmentRotation"), environnementRotation);
			glUniform1f(loc("uEnvironmentMaxLod"), environnementLodMax);

			// Unites : 0 profondeur, 1 epaisseur, 2 normales, 3 accumulation, 4 environnement HDR.
			glActiveTexture(kTexture0 + 0);
			glBindTexture(GL_TEXTURE_2D, textureProfondeur);
			glUniform1i(loc("uFluidDepth"), 0);

			glActiveTexture(kTexture0 + 1);
			glBindTexture(GL_TEXTURE_2D, textureEpaisseur);
			glUniform1i(loc("uFluidThickness"), 1);

			glActiveTexture(kTexture0 + 2);
			glBindTexture(GL_TEXTURE_2D, textureNormales);
			glUniform1i(loc("uFluidNormal"), 2);

			glActiveTexture(kTexture0 + 3);
			glBindTexture(GL_TEXTURE_2D, texturePrecedente);
			glUniform1i(loc("uPreviousFrame"), 3);
			glUniform1i(loc("uSampleIndex"), indiceEchantillon);

			glActiveTexture(kTexture0 + 4);
			glBindTexture(GL_TEXTURE_2D, textureEnvironnement);
			glUniform1i(loc("uEnvironment"), 4);

			glActiveTexture(kTexture0 + 5);
			glBindTexture(GL_TEXTURE_2D, textureFoam);
			glUniform1i(loc("uFoamBuffer"), 5);

			glBindVertexArray(vaoQuad);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindVertexArray(0);

			// Nettoyage des liaisons et restauration de l'etat attendu par les autres passes.
			for (int unite = 0; unite < 6; ++unite) {
				glActiveTexture(kTexture0 + (GLenum)unite);
				glBindTexture(GL_TEXTURE_2D, 0);
			}
			glActiveTexture(kTexture0);
			glUseProgram(0);
			glDepthMask(GL_TRUE);
			glEnable(GL_DEPTH_TEST);
			verifierErreurs("RenduParticules::dessinerPathTracer");
		}

		// Affiche une texture d'accumulation lineaire avec tone mapping HDR.
		void afficherResultatHDR(GLuint textureSource, int largeurSource, int hauteurSource,
			int largeurFenetre, int hauteurFenetre, float exposition) const {
			glBindFramebuffer(kFramebuffer, 0);
			glViewport(0, 0, largeurFenetre, hauteurFenetre);
			glDisable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glUseProgram(progTonemap);
			glActiveTexture(kTexture0);
			glBindTexture(GL_TEXTURE_2D, textureSource);
			glUniform1i(glGetUniformLocation(progTonemap, "uSource"), 0);
			glUniform2f(glGetUniformLocation(progTonemap, "uSourceSize"), (float)largeurSource, (float)hauteurSource);
			glUniform2f(glGetUniformLocation(progTonemap, "uOutputSize"), (float)largeurFenetre, (float)hauteurFenetre);
			glUniform1f(glGetUniformLocation(progTonemap, "uExposure"), exposition);
			glBindVertexArray(vaoQuad);
			glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			glBindVertexArray(0);
			glBindTexture(GL_TEXTURE_2D, 0);
			glUseProgram(0);
			glDepthMask(GL_TRUE);
			glEnable(GL_DEPTH_TEST);
		}

		// Dessine les white particles dans le FBO RGBA32F deja lie par l'appelant.
		// Depth test/write et sortie RGBA identiques a BillboardFoam.shader.
		void dessinerFoamBuffer(const ParametresCamera& c, const float* donnees, std::size_t n) {
			if (!donnees || n == 0) return;
			uploaderEffets(donnees, n);
			glEnable(GL_DEPTH_TEST);
			glDepthFunc(GL_LEQUAL);
			glDepthMask(GL_TRUE);
			glDisable(GL_BLEND);
			glUseProgram(progFoamBuffer);
			envoyerCamera(progFoamBuffer, c);
			glBindVertexArray(vaoEffetsPhase6);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)n);
			glBindVertexArray(0);
			glUseProgram(0);
			glDepthFunc(GL_LESS);
			verifierErreurs("RenduParticules::dessinerFoamBuffer");
		}

		// Fallback de diagnostic hors path tracing : les memes billboards ronds, en blanc.
		void dessinerEffetsPhase6(const ParametresCamera& c, const float* donnees, std::size_t n,
			int largeurFenetre, int hauteurFenetre) {
			if (!donnees || n == 0) return;
			uploaderEffets(donnees, n);
			glBindFramebuffer(kFramebuffer, 0);
			glViewport(0, 0, largeurFenetre, hauteurFenetre);
			glDisable(GL_DEPTH_TEST);
			glDepthMask(GL_FALSE);
			glDisable(GL_BLEND);
			glUseProgram(progEffetsPhase6);
			envoyerCamera(progEffetsPhase6, c);
			glBindVertexArray(vaoEffetsPhase6);
			glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)n);
			glBindVertexArray(0);
			glUseProgram(0);
			glDepthMask(GL_TRUE);
			glEnable(GL_DEPTH_TEST);
			verifierErreurs("RenduParticules::dessinerEffetsPhase6");
		}

		void detruire() {
			if (vboCoins) glDeleteBuffers(1, &vboCoins);
			if (vboPositions) glDeleteBuffers(1, &vboPositions);
			if (vboBoite) glDeleteBuffers(1, &vboBoite);
			if (vboEffetsPhase6) glDeleteBuffers(1, &vboEffetsPhase6);
			if (vaoParticules) glDeleteVertexArrays(1, &vaoParticules);
			if (vaoBoite) glDeleteVertexArrays(1, &vaoBoite);
			if (vaoEffetsPhase6) glDeleteVertexArrays(1, &vaoEffetsPhase6);
			if (progParticules) glDeleteProgram(progParticules);
			if (progLignes) glDeleteProgram(progLignes);
			if (progProfondeur) glDeleteProgram(progProfondeur);
			if (progEpaisseur) glDeleteProgram(progEpaisseur);
			if (progLissage) glDeleteProgram(progLissage);
			if (vboQuad) glDeleteBuffers(1, &vboQuad);
			if (vaoQuad) glDeleteVertexArrays(1, &vaoQuad);
			if (progNormales) glDeleteProgram(progNormales);
			if (progPathTracer) glDeleteProgram(progPathTracer);
			if (progTonemap) glDeleteProgram(progTonemap);
			if (progEffetsPhase6) glDeleteProgram(progEffetsPhase6);
			if (progFoamBuffer) glDeleteProgram(progFoamBuffer);
			vboCoins = vboPositions = vboBoite = vboEffetsPhase6 = vaoParticules = vaoBoite = vaoEffetsPhase6 = progParticules = progLignes = progProfondeur = progEpaisseur = progLissage = vaoQuad = vboQuad = progNormales = progPathTracer = progTonemap = progEffetsPhase6 = progFoamBuffer = 0;
		}

	private:
		void uploaderEffets(const float* donnees, std::size_t n) {
			const std::ptrdiff_t octets = (std::ptrdiff_t)(n * 13u * sizeof(float));
			glBindBuffer(kArrayBuffer, vboEffetsPhase6);
			if (n > capaciteEffetsPhase6) {
				glBufferData(kArrayBuffer, octets, donnees, kStreamDraw);
				capaciteEffetsPhase6 = n;
			} else {
				glBufferData(kArrayBuffer, (std::ptrdiff_t)(capaciteEffetsPhase6 * 13u * sizeof(float)), nullptr, kStreamDraw);
				glBufferSubData(kArrayBuffer, 0, octets, donnees);
			}
			glBindBuffer(kArrayBuffer, 0);
		}

		static void envoyerCamera(GLuint p, const ParametresCamera& c) {
			glUniform3f(glGetUniformLocation(p, "uCamPos"), c.pos[0], c.pos[1], c.pos[2]);
			glUniform3f(glGetUniformLocation(p, "uCamAvant"), c.avant[0], c.avant[1], c.avant[2]);
			glUniform3f(glGetUniformLocation(p, "uCamDroite"), c.droite[0], c.droite[1], c.droite[2]);
			glUniform3f(glGetUniformLocation(p, "uCamHaut"), c.haut[0], c.haut[1], c.haut[2]);
			glUniform1f(glGetUniformLocation(p, "uTanDemiFov"), std::tan(0.5f * c.fovDeg * 3.14159265f / 180.0f));
			glUniform1f(glGetUniformLocation(p, "uAspect"), c.aspect);
			glUniform1f(glGetUniformLocation(p, "uProche"), c.proche);
			glUniform1f(glGetUniformLocation(p, "uLoin"), c.loin);
		}

		GLuint progParticules = 0, progLignes = 0;
		GLuint progProfondeur = 0, progEpaisseur = 0;
		GLuint progLissage = 0;
		GLuint progNormales = 0;
		GLuint progPathTracer = 0;
		GLuint progTonemap = 0;
		GLuint progEffetsPhase6 = 0, progFoamBuffer = 0;
		GLuint vaoQuad = 0, vboQuad = 0;
		GLuint vaoParticules = 0, vaoBoite = 0;
		GLuint vaoEffetsPhase6 = 0, vboEffetsPhase6 = 0;
		GLuint vboCoins = 0, vboPositions = 0, vboBoite = 0;
		std::size_t capacite = 0, nbParticules = 0;
		std::size_t capaciteEffetsPhase6 = 0;
	};

} // namespace glx