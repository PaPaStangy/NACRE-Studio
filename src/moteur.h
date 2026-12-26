// Nacre Studio : pilotage du moteur d'OBS (libobs 33). Licence GPL v2 ou ultérieure.
#pragma once
#include <obs.h>
#include <obs-module.h>
#include <util/platform.h>
#include <util/dstr.h>
#include <graphics/matrix4.h>
#include "outils.h"
#include "webcam.h"
#include "pilote.h"
#include "comptes.h"
#include <set>
#include <atomic>
#include <memory>
#include <thread>
#include <cmath>
#include <ctime>
#include <condition_variable>

using Encodeur = std::shared_ptr<obs_encoder_t>;
struct Donnees {
	obs_data_t *d = obs_data_create();
	Donnees() = default;
	Donnees(const Donnees &) = delete;
	~Donnees() { obs_data_release(d); }
	Donnees &t(const char *k, const std::string &v) { obs_data_set_string(d, k, v.c_str()); return *this; }
	Donnees &n(const char *k, long long v) { obs_data_set_int(d, k, v); return *this; }
	Donnees &b(const char *k, bool v) { obs_data_set_bool(d, k, v); return *this; }
	operator obs_data_t *() const { return d; }
};

enum Etat { DEPART, MARCHE, RECONNEXION, FINI };
struct Sortie {
	std::string id, nom;
	obs_output_t *o = nullptr;
	obs_service_t *svc = nullptr;
	std::vector<Encodeur> enc;
	std::atomic<int> etat{DEPART}, code{0};
	std::string erreur, fichier;
	ULONGLONG debut = GetTickCount64(), octets = 0, tOctets = 0;
	double debit = 0;
	bool seule = false; // caméra TikTok allumée à part
	bool voulu = false; // arrêt demandé par l'utilisateur
	static void sDebut(void *p, calldata_t *) { auto s = (Sortie *)p; s->etat = MARCHE; s->debut = GetTickCount64(); }
	static void sFin(void *p, calldata_t *c)
	{
		auto s = (Sortie *)p;
		s->code = (int)calldata_int(c, "code");
		const char *e = obs_output_get_last_error(s->o);
		s->erreur = e ? e : "";
		s->etat = FINI;
	}
	static void sRe(void *p, calldata_t *) { ((Sortie *)p)->etat = RECONNEXION; }
	static void sOk(void *p, calldata_t *) { ((Sortie *)p)->etat = MARCHE; }
	Sortie(const char *type, std::string i, std::string n, obs_data_t *reg) : id(i), nom(n)
	{
		o = obs_output_create(type, i.c_str(), reg, nullptr);
		if (!o) return;
		auto h = obs_output_get_signal_handler(o);
		signal_handler_connect(h, "start", sDebut, this);
		signal_handler_connect(h, "stop", sFin, this);
		signal_handler_connect(h, "reconnect", sRe, this);
		signal_handler_connect(h, "reconnect_success", sOk, this);
	}
	~Sortie()
	{
		if (o) {
			auto h = obs_output_get_signal_handler(o);
			signal_handler_disconnect(h, "start", sDebut, this);
			signal_handler_disconnect(h, "stop", sFin, this);
			signal_handler_disconnect(h, "reconnect", sRe, this);
			signal_handler_disconnect(h, "reconnect_success", sOk, this);
			if (obs_output_active(o)) obs_output_force_stop(o);
			obs_output_release(o);
		}
		obs_service_release(svc);
	}
};

// Réglages de l'encodeur, du plus beau au plus léger. "origine" = réglages d'origine d'OBS, pour comparer.
struct Niveau { const char *nom, *direct, *video; int cq; };
static const Niveau NIVEAUX[4] = {{"Qualité maximale", "p5", "p5", 19}, {"Équilibré", "p4", "p4", 20}, {"Léger", "p3", "p3", 21}, {"Très léger", "p1", "p1", 23}};

class Moteur {
public:
	json reg;                      // réglages (sans les clés)
	std::recursive_mutex verrou;   // protège tout ce qui suit
	std::atomic<bool> pret{false};
	bool iaFond = false, camVirtuelle = false, nvenc = false, hevc = false, goxlr = false, essai = false;
	json regDepart;                // copie figée, lue pendant le démarrage
	std::string erreurDepart, scene = "jeu", alerte;
	std::vector<std::unique_ptr<Sortie>> sorties;
	std::map<std::string, std::string> derniere; // dernière erreur, par sortie
	std::string dernierFichier;
	int reperes = 0;
	bool microCoupe = false;
	std::atomic<int> nacre{-1};    // -1 : Nacre absent, 0 : micro ouvert, 1 : micro coupé dans Nacre
	std::atomic<float> nivMic{-60}, nivMix{-60};
	json banc = {{"etat", "rien"}};
	std::atomic<bool> bancStop{false};
	Mesure mesure;
	double cpu = 0;
	int encU = -1, gpuU = -1;

	Moteur() { essai = getenv("NSTEST") != nullptr; charge(); regDepart = copie = reg; pilote.essai = essai; }

	/* ---------- réglages ---------- */
	static json defauts()
	{
		return json::parse(R"({"configure":false,"simple":true,
"jeu":{"type":"auto","appareil":"","ecran":"","son":true},
"cam":{"on":false,"appareil":"","taille":"","fps":0,"forme":0,"miroir":false,"envers":false,"zoom":100,"dx":0,"dy":0,"lum":0,"contraste":0,"ombres":0,"satur":0,"temp":0,"teinte":0,"nettete":0,"bord":0,"arrondi":0,"bordCoul":"#8b6cff","fond":"non","cleCoul":"green","cleForce":40,"cleDoux":8,"flou":50,"retard":0,"analysee":false,"materiel":{},"base":{}},
"scenes":{"jeu":[],"discussion":[],"pause":[],"fin":[]},
"comptes":{"tw":{"id":"","chaine":""},"yt":{"id":""}},
"titre":{"texte":"","tw":true,"yt":true,"tk":true},
"alertes":{"on":true,"son":true,"duree":6,"suivi":true,"abo":true,"don":true,"raid":true},
"son":{"nacre":true,"micro":"default","volMicro":100,"volPc":100,"bruit":false,"pistes":true},
"textes":{"microPause":true},
"video":{"taille":1440,"fps":60,"dossier":"","nom":"","episode":1,"camSeule":false,"jeuSeul":false,"replay":30},
"live":{"tw":{"on":true,"debit":6},"yt":{"on":true,"debit":12,"taille":1080},"autre":{"on":false,"debit":6,"url":"","nom":"Autre site"},"tk":{"on":false,"mode":"studio","debit":6,"url":""},"separe":true,"enregistrer":true},
"perf":{"niveau":0,"apercuJeu":true},"maj":{"auto":true,"vue":""}})");
	}
	static void complete(json &a, const json &d)
	{
		for (auto &[k, v] : d.items()) {
			if (!a.contains(k) || a[k].type_name() != std::string(v.type_name())) a[k] = v;
			else if (v.is_object()) complete(a[k], v);
		}
	}
	static void borne(json &j, const char *k, int a, int b) { j[k] = std::clamp((int)j[k].get<double>(), a, b); }
	void verifie()
	{
		complete(reg, defauts());
		auto &c = reg["cam"];
		borne(c, "forme", 0, 3); borne(c, "zoom", 100, 400); borne(c, "fps", 0, 60); borne(c, "bord", 0, 12); borne(c, "arrondi", 0, 100);
		for (auto k : {"dx", "dy", "lum", "contraste", "ombres", "satur", "temp", "teinte"}) borne(c, k, -100, 100);
		for (auto k : {"nettete", "cleForce", "cleDoux", "flou"}) borne(c, k, 0, 100);
		borne(c, "retard", 0, 500);
		json mat = json::object(); // réglages internes voulus : { "point": { "v": 35, "auto": false } }
		if (c["materiel"].is_object()) for (auto &p : Pilote::liste()) if (c["materiel"].contains(p.id)) if (auto &x = c["materiel"][p.id]; x.is_object() && x.contains("v") && x["v"].is_number() && x.contains("auto") && x["auto"].is_boolean()) mat[p.id] = {{"v", (long)x["v"].get<double>()}, {"auto", x["auto"]}};
		c["materiel"] = mat;
		json base = json::object(); // réglages trouvés par l'analyse : les styles s'ajoutent dessus
		if (c["base"].is_object()) for (auto k : {"lum", "contraste", "ombres", "satur", "temp", "teinte", "nettete"}) if (c["base"].contains(k) && c["base"][k].is_number()) base[k] = std::clamp((int)c["base"][k].get<double>(), -100, 100);
		c["base"] = base;
		borne(reg["alertes"], "duree", 3, 15); borne(reg["live"]["tk"], "debit", 2, 8);
		verifieScenes();
		borne(reg["son"], "volMicro", 0, 100); borne(reg["son"], "volPc", 0, 100);
		auto &v = reg["video"];
		if (v["taille"] != 1080 && v["taille"] != 1440 && v["taille"] != 2160) v["taille"] = 1440;
		if (v["fps"] != 30 && !essai) v["fps"] = 60;
		borne(v, "episode", 1, 9999); borne(v, "replay", 0, 120);
		borne(reg["live"]["tw"], "debit", 2, 8); borne(reg["live"]["yt"], "debit", 3, 40); borne(reg["live"]["autre"], "debit", 2, 40);
		if (reg["live"]["yt"]["taille"] != 1440 || v["taille"] < 1440) reg["live"]["yt"]["taille"] = 1080;
		borne(reg["perf"], "niveau", 0, 3);
	}
	/* ---------- éléments des scènes : place en fractions de l'image, [gauche, haut, largeur, hauteur] ---------- */
	static json elem(const char *id, const char *t, json h, json v, bool rh = false, bool rv = false) { return {{"id", id}, {"t", t}, {"vu", true}, {"h", h}, {"v", v}, {"rh", rh}, {"rv", rv}, {"texte", ""}, {"cible", ""}}; }
	static json scenesDepart(double cx, double cy, double cl, bool cam)
	{
		json p = {0, 0, 1, 1}, camP = {cx, cy, cl, cl}, camV = {.06, .03, .88, .88 * 9 / 16 * 9 / 16}, al = {.3, .04, .4, .4 * 16 / 9 * .24}, alV = {.08, .34, .84, .84 * 9 / 16 * .24};
		auto jeu = elem("jeu", "jeu", p, json{0, .33, 1, .67}, false, true), c = elem("cam", "cam", camP, camV), a = elem("alerte", "alerte", al, alV), f = elem("fond", "fond", p, p, true, true);
		json g = elem("camg", "cam", json{.1, .1, .8, .8}, json{.03, .3, .94, .94 * 9 / 16 * 9 / 16}), jg = elem("jeug", "jeu", json{.1, .1, .8, .8}, json{.03, .3, .94, .94 * 9 / 16 * 9 / 16});
		json s;
		s["jeu"] = {jeu, c, a};
		s["discussion"] = cam ? json{f, g, a} : json{f, jg, a};
		for (int i = 0; i < 2; i++) { json t = elem(i ? "fin" : "pause", "texte", json{.05, .354, .9, .9 * 16 / 9 * 420 / 2300}, json{.04, .44, .92, .92 * 9 / 16 * 420 / 2300}); t["texte"] = i ? "Merci, à bientôt !" : "Je reviens vite"; s[i ? "fin" : "pause"] = {f, t, a}; }
		return s;
	}
	static bool idBon(const std::string &s) { return !s.empty() && s.size() <= 16 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return isalnum(c); }); }
	static bool boiteBonne(const json &b) { return b.is_array() && b.size() == 4 && std::all_of(b.begin(), b.end(), [](const json &x) { return x.is_number() && std::fabs(x.get<double>()) < 10; }); }
	void verifieScenes()
	{
		static const std::set<std::string> T = {"jeu", "cam", "alerte", "fond", "texte", "image", "ecran", "fenetre"};
		json d = scenesDepart(.752, .028, .22, reg["cam"]["on"]);
		for (auto k : IDS) {
			auto &s = reg["scenes"][k];
			json n = json::array();
			std::set<std::string> vus;
			if (s.is_array()) for (auto &e : s) {
				if (!e.is_object() || n.size() >= 20 || !idBon(e.value("id", "")) || !T.count(e.value("t", "")) || !vus.insert(e["id"]).second) continue;
				complete(e, elem("x", "jeu", json{0, 0, 1, 1}, json{0, 0, 1, 1}));
				if (!boiteBonne(e["h"]) || !boiteBonne(e["v"])) continue;
				for (auto f : {"h", "v"}) for (int i = 2; i < 4; i++) e[f][i] = std::max(.01, e[f][i].get<double>());
				n.push_back(e);
			}
			s = n.empty() ? d[k] : n;
		}
	}
	void charge()
	{
		reg = json::parse(lit(donnees() / L"reglages.json"), nullptr, false);
		if (!reg.is_object()) reg = json::object();
		if (reg.contains("cam") && reg["cam"].contains("coin") && reg["cam"]["coin"].is_number()) { // réglages de la version 1.0
			auto &c = reg["cam"];
			double l = c.value("taille", 22) / 100.0;
			int k = c["coin"];
			if (c.value("carre", false)) c["forme"] = 1;
			reg["scenes"] = scenesDepart(k % 2 ? 1 - .028 * 9 / 16 - l : .028 * 9 / 16, k > 1 ? 1 - .028 - l : .028, l, c.value("on", false));
			if (reg.contains("textes")) for (int i = 0; i < 2; i++) if (auto &t = reg["textes"]; t.contains(i ? "fin" : "pause")) reg["scenes"][i ? "fin" : "pause"][1]["texte"] = t[i ? "fin" : "pause"];
			for (auto x : {"coin", "taille", "carre"}) c.erase(x);
		}
		verifie();
		cles = json::parse(lit(donnees() / L"cles.json"), nullptr, false);
		if (!cles.is_object()) cles = json::object();
	}
	void sauve() { ecritSur(donnees() / L"reglages.json", reg.dump(1)); std::lock_guard l(vCopie); copie = reg; }
	std::mutex vCopie, vCles;
	json copie; // lue par les comptes sans déranger le moteur
	json reglages() { std::lock_guard l(vCopie); return copie; }
	std::string secret(const std::string &k) { std::lock_guard l(vCles); return cles.contains(k) ? dechiffre(cles[k]) : ""; }
	void garde(const std::string &k, const std::string &s) { std::lock_guard l(vCles); if (s.empty()) cles.erase(k); else cles[k] = chiffre(s); ecritSur(donnees() / L"cles.json", cles.dump()); }
	bool aCle(const std::string &p) { std::lock_guard l(vCles); return cles.contains(p) && !cles[p].get<std::string>().empty(); }
	std::string metCle(const std::string &p, std::string k)
	{
		std::lock_guard l(vCles);
		k.erase(std::remove_if(k.begin(), k.end(), [](unsigned char c) { return c <= 32; }), k.end());
		if (k.empty()) cles.erase(p);
		else {
			std::string c = chiffre(k);
			SecureZeroMemory(k.data(), k.size());
			if (c.empty()) return "Windows n'a pas pu protéger la clé.";
			cles[p] = c;
		}
		return ecritSur(donnees() / L"cles.json", cles.dump()) ? "" : "Impossible d'enregistrer la clé.";
	}

	/* ---------- démarrage ---------- */
	bool demarre()
	{
		std::lock_guard l(verrou);
		if (!obs_startup("fr-FR", nullptr, nullptr)) return erreurDepart = "Le moteur vidéo n'a pas démarré.", false;
		obs_add_data_path("../../data/libobs/");
		obs_audio_info a = {48000, SPEAKERS_STEREO};
		if (!video() || !obs_reset_audio(&a)) return erreurDepart.empty() ? erreurDepart = "Le son n'a pas démarré." : "", false;
		// Seulement les modules utiles : moins de mémoire et de processeur qu'OBS complet.
		for (const char *m : {"obs-x264", "obs-nvenc", "obs-ffmpeg", "obs-outputs", "rtmp-services", "win-capture", "win-dshow", "win-wasapi", "obs-filters", "obs-transitions", "image-source", "nv-filters"}) {
			std::string b = std::string("../../core/") + m + "/";
			obs_module_t *mod;
			int c = obs_open_module(&mod, (b + m + ".dll").c_str(), (b + "data").c_str());
			if (c != MODULE_SUCCESS || !obs_init_module(mod)) blog(LOG_WARNING, "[Nacre Studio] module %s non chargé (%d)", m, c);
		}
		obs_post_load_modules();
		const char *id;
		for (size_t i = 0; obs_enum_encoder_types(i, &id); i++) {
			if (!strcmp(id, "obs_nvenc_h264_tex")) nvenc = true;
			if (!strcmp(id, "obs_nvenc_hevc_tex")) hevc = true;
		}
		for (size_t i = 0; obs_enum_filter_types(i, &id); i++) if (!strcmp(id, "nv_greenscreen_filter")) iaFond = true;
		for (size_t i = 0; obs_enum_output_types(i, &id); i++) if (!strcmp(id, "virtualcam_output")) camVirtuelle = true;
		mireEnregistre();
		Webcam::enregistre();
		Alertes::enregistre();
		for (int i = 0; i < 2; i++) (i ? Alertes::unique().normal : Alertes::unique().gras) = u8(fs::absolute(i ? L"../../data/onest-normal.ttf" : L"../../data/onest-gras.ttf").wstring());
		construit();
		obs_add_main_rendered_callback(apercuRendu, this);
		pret = true;
		return true;
	}
	void arrete()
	{
		std::lock_guard l(verrou);
		if (!pret) return;
		pret = false;
		obs_remove_main_rendered_callback(apercuRendu, this);
		sorties.clear();
		libereDebout();
		demonte();
		obs_enter_graphics();
		gs_texrender_destroy(aTex);
		gs_texrender_destroy(pTex);
		for (auto &s : aStage) gs_stagesurface_destroy(s);
		obs_leave_graphics();
		obs_shutdown();
	}
	int H() { return reg["video"]["taille"]; }
	int L() { return H() * 16 / 9; }
	obs_video_info infos(int h, bool debout = false)
	{
		obs_video_info o = {};
		o.graphics_module = "libobs-d3d11";
		o.fps_num = reg["video"]["fps"];
		if (essai && getenv("NSFPS")) o.fps_num = atoi(getenv("NSFPS"));
		o.fps_den = 1;
		o.base_width = o.output_width = h * 16 / 9;
		o.base_height = o.output_height = h;
		if (debout) o.base_width = o.output_width = 1080, o.base_height = o.output_height = 1920;
		o.output_format = VIDEO_FORMAT_NV12;
		o.gpu_conversion = true;
		o.colorspace = VIDEO_CS_709;
		o.range = VIDEO_RANGE_PARTIAL;
		o.scale_type = OBS_SCALE_BICUBIC;
		return o;
	}
	bool video()
	{
		auto o = infos(H());
		int r = obs_reset_video(&o);
		if (r == OBS_VIDEO_SUCCESS) return true;
		erreurDepart = r == OBS_VIDEO_NOT_SUPPORTED ? "Ta carte graphique n'est pas reconnue. Mets à jour son pilote." : "La carte graphique n'a pas répondu.";
		return false;
	}

	/* ---------- sources et scènes ---------- */
	obs_scene_t *sc[4] = {}, *sv[4] = {}; // image large, image debout (téléphones)
	obs_source_t *transition = nullptr, *transitionV = nullptr, *jeu = nullptr, *cam = nullptr, *alertes = nullptr, *fond = nullptr, *mic = nullptr, *pc = nullptr, *mix = nullptr, *vocal = nullptr;
	std::map<std::string, obs_source_t *> propres; // textes, images et fenêtres ajoutés
	obs_volmeter_t *vm = nullptr, *vx = nullptr;
	static constexpr const char *IDS[4] = {"jeu", "discussion", "pause", "fin"};

	static obs_source_t *cree(const char *id, const char *nom, obs_data_t *d) { return obs_source_create(id, nom, d, nullptr); }
	static void lib(obs_source_t *&s) { if (s) { obs_source_remove(s); obs_source_release(s); s = nullptr; } }

	// Textes et images : dessinés ou choisis dans la fenêtre, rangés avec les réglages.
	static fs::path fichierElem(const std::string &id)
	{
		std::error_code e;
		for (auto x : {L".png", L".gif", L".jpg"}) if (fs::path p = donnees() / large("element-" + id).append(x); fs::exists(p, e)) return p;
		if (id == "pause" || id == "fin") {
			if (fs::path p = donnees() / large("texte-" + id + ".png"); fs::exists(p, e)) return p;
			return fs::absolute(L"../../data") / large("texte-" + id + ".png");
		}
		return {};
	}
	std::string metFichier(const std::string &id, const std::string &b64)
	{
		std::string d = deBase64(b64);
		const wchar_t *x = !d.compare(0, 4, "\x89PNG") ? L".png" : !d.compare(0, 4, "GIF8") ? L".gif" : !d.compare(0, 3, "\xff\xd8\xff") ? L".jpg" : nullptr;
		if (!x || !idBon(id)) return "Cette image n'est pas reconnue. Prends un fichier PNG, JPG ou GIF.";
		std::lock_guard l(verrou);
		std::error_code e;
		for (auto y : {L".png", L".gif", L".jpg"}) fs::remove(donnees() / large("element-" + id).append(y), e);
		if (!ecritSur(donnees() / large("element-" + id).append(x), d)) return "Impossible d'enregistrer l'image.";
		if (auto i = propres.find(id); i != propres.end()) obs_source_update(i->second, Donnees().t("file", u8(fichierElem(id).wstring())));
		return "";
	}
	obs_source_t *sourceDe(const json &e)
	{
		std::string t = e["t"], id = e["id"], c = e["cible"];
		if (t == "jeu") return jeu;
		if (t == "cam") return cam;
		if (t == "alerte") return alertes;
		if (t == "fond") return fond;
		auto i = propres.find(id);
		if (i != propres.end()) return i->second;
		obs_source_t *s = nullptr;
		if (t == "ecran") s = cree("monitor_capture", id.c_str(), Donnees().t("monitor_id", c.empty() ? ecranDefaut("") : c));
		else if (t == "fenetre") s = cree("window_capture", id.c_str(), Donnees().t("window", c).n("method", 0).n("priority", 1).b("cursor", false));
		else s = cree("image_source", id.c_str(), Donnees().t("file", u8(fichierElem(id).wstring())));
		if (s) propres[id] = s;
		return s;
	}
	std::string ecranDefaut(const std::string &voulu)
	{
		auto q = liste("monitor_capture", "monitor_id");
		if (!voulu.empty() && std::any_of(q.begin(), q.end(), [&](auto &x) { return x.first == voulu; })) return voulu;
		for (auto &x : q) if (x.first != "DUMMY") return x.first;
		return "";
	}
	// Accorde une scène du moteur avec la liste d'éléments, en ne touchant qu'à ce qui change :
	// déplacer la caméra ne relance ni la caméra ni la capture du jeu.
	std::map<obs_scene_t *, std::map<std::string, obs_sceneitem_t *>> places;
	void accorde(obs_scene_t *s, const json &els, bool debout)
	{
		auto &P = places[s];
		std::set<std::string> gardes;
		int l = debout ? 1080 : L(), h = debout ? 1920 : H(), rang = 0;
		for (auto &e : els) {
			obs_source_t *x = sourceDe(e);
			std::string id = e["id"];
			if (!x) continue;
			auto i = P.find(id);
			if (i != P.end() && obs_sceneitem_get_source(i->second) != x) { obs_sceneitem_remove(i->second); P.erase(i); i = P.end(); }
			obs_sceneitem_t *it = i != P.end() ? i->second : (P[id] = obs_scene_add(s, x));
			gardes.insert(id);
			const json &b = e[debout ? "v" : "h"];
			double bx = b[0], by = b[1], bl = b[2], bh = b[3];
			bool plein = e[debout ? "rv" : "rh"], etire = e["t"] == "fond";
			vec2 p, t;
			vec2_set(&p, (float)((bx + bl / 2) * l), (float)((by + bh / 2) * h));
			vec2_set(&t, (float)(bl * l), (float)(bh * h));
			obs_sceneitem_defer_update_begin(it);
			obs_sceneitem_set_alignment(it, OBS_ALIGN_CENTER);
			obs_sceneitem_set_pos(it, &p);
			obs_sceneitem_set_bounds_type(it, plein || etire ? OBS_BOUNDS_SCALE_OUTER : OBS_BOUNDS_SCALE_INNER);
			obs_sceneitem_set_bounds_alignment(it, OBS_ALIGN_CENTER);
			obs_sceneitem_set_bounds(it, &t);
			obs_sceneitem_set_bounds_crop(it, plein || etire);
			obs_sceneitem_set_scale_filter(it, OBS_SCALE_BICUBIC);
			obs_sceneitem_set_visible(it, e["vu"]);
			obs_sceneitem_defer_update_end(it);
			obs_sceneitem_set_order_position(it, rang++);
		}
		for (auto i = P.begin(); i != P.end();) if (!gardes.count(i->first)) { obs_sceneitem_remove(i->second); i = P.erase(i); } else ++i;
	}
	void placeTout()
	{
		std::set<std::string> utiles;
		for (int i = 0; i < 4; i++) {
			for (auto &e : reg["scenes"][IDS[i]]) utiles.insert(e["id"]);
			accorde(sc[i], reg["scenes"][IDS[i]], false);
			accorde(sv[i], reg["scenes"][IDS[i]], true);
		}
		for (auto i = propres.begin(); i != propres.end();) if (!utiles.count(i->first)) { lib(i->second); i = propres.erase(i); } else ++i;
	}
	/* ---------- webcam ---------- */
	obs_source_t *fCam = nullptr, *fFond = nullptr, *fRetard = nullptr;
	void otePuis(obs_source_t *&f) { if (f) { if (cam) obs_source_filter_remove(cam, f); obs_source_release(f); f = nullptr; } }
	void majCam()
	{
		auto &C = reg["cam"];
		bool veut = C["on"] && (essai || !C["appareil"].get<std::string>().empty());
		if (!veut) { otePuis(fCam); otePuis(fFond); otePuis(fRetard); lib(cam); return; }
		Donnees d;
		std::string app = C["appareil"], taille = C["taille"];
		int fps = C["fps"];
		if (essai) d.t("file", u8(fs::absolute(L"../../essai-cam.png").wstring()));
		else {
			d.t("video_device_id", app).t("last_video_device_id", app).b("hw_decode", true).n("audio_output_mode", 0);
			d.n("res_type", taille.empty() && !fps ? 0 : 1);
			if (!taille.empty() || fps) d.t("resolution", taille.empty() ? "1920x1080" : taille).t("last_resolution", taille.empty() ? "1920x1080" : taille).n("frame_interval", fps ? 10000000 / fps : -1);
		}
		static std::string avant;
		std::string cle = app + "|" + taille + "|" + std::to_string(fps);
		if (!cam) { cam = cree(essai ? "image_source" : "dshow_input", "Caméra", d); if (cam) obs_source_set_audio_mixers(cam, 0); }
		else if (cle != avant) obs_source_update(cam, d); // on ne relance la caméra que si l'appareil ou son format change
		if (cle != avant) materielAPoser = GetTickCount64() + 2500; // la caméra oublie parfois ses réglages quand elle s'allume
		avant = cle;
		if (!cam) return;
		std::string F = C["fond"];
		const char *type = F == "vert" ? "chroma_key_filter_v2" : F == "ia" && iaFond ? "nv_greenscreen_filter" : F == "flou" && iaFond ? "nv_background_blur_filter" : nullptr;
		if (fFond && (!type || strcmp(obs_source_get_id(fFond), type))) otePuis(fFond);
		if (type) {
			Donnees k;
			if (F == "vert") k.t("key_color_type", C["cleCoul"]).n("similarity", 10 + (int)C["cleForce"] * 9).n("smoothness", 1 + (int)C["cleDoux"] * 10).n("spill", 100);
			else if (F == "ia") k.n("mode", 0).n("processing_interval", 1);
			else k.n("mode", 0), obs_data_set_double(k, "intensity", (int)C["flou"] / 100.0);
			if (!fFond) { fFond = obs_source_create(type, "Fond de la caméra", k, nullptr); if (fFond) obs_source_filter_add(cam, fFond); }
			else obs_source_update(fFond, k);
		}
		int ret = C["retard"];
		if (!ret || essai) otePuis(fRetard);
		else if (!fRetard) { fRetard = obs_source_create("async_delay_filter", "Retard", Donnees().n("delay_ms", ret), nullptr); if (fRetard) obs_source_filter_add(cam, fRetard); }
		else obs_source_update(fRetard, Donnees().n("delay_ms", ret));
		Donnees w;
		for (auto k : {"forme"}) w.n(k, (int)C[k]);
		w.b("miroir", C["miroir"]).b("envers", C["envers"]);
		for (auto k : {"zoom", "dx", "dy", "lum", "contraste", "ombres", "satur", "temp", "teinte", "nettete", "bord", "arrondi"}) obs_data_set_double(w, k, (int)C[k]);
		unsigned rvb = (unsigned)strtoul(C["bordCoul"].get<std::string>().c_str() + (C["bordCoul"].get<std::string>()[0] == '#'), nullptr, 16);
		w.n("bordCoul", 0xff000000u | (rvb & 255) << 16 | (rvb & 0xff00) | (rvb >> 16 & 255));
		if (!fCam) { fCam = obs_source_create("nacre_webcam", "Réglages de la caméra", w, nullptr); if (fCam) obs_source_filter_add(cam, fCam); }
		else obs_source_update(fCam, w);
		if (fCam) obs_source_filter_set_order(cam, fCam, OBS_ORDER_MOVE_TOP); // toujours en dernier, après le fond
	}
	/* ---------- réglages internes de la caméra ---------- */
	Pilote pilote;
	std::mutex vPilote;
	ULONGLONG materielAPoser = 0;
	json materiel()
	{
		json R = reglages();
		std::lock_guard l(vPilote);
		return R["cam"]["on"].get<bool>() && pilote.ouvre(R["cam"]["appareil"]) ? pilote.tout() : json::object();
	}
	std::string metMateriel(const std::string &id, long v, bool autom)
	{
		json R = reglages();
		{
			std::lock_guard l(vPilote);
			if (!pilote.ouvre(R["cam"]["appareil"]) || !pilote.met(id, v, autom)) return "Ta caméra refuse ce réglage.";
		}
		std::lock_guard l(verrou);
		reg["cam"]["materiel"][id] = {{"v", v}, {"auto", autom}};
		sauve();
		return "";
	}
	void poseMateriel()
	{
		json R = reglages();
		std::lock_guard l(vPilote);
		if (R["cam"]["materiel"].empty() || !pilote.ouvre(R["cam"]["appareil"])) return;
		for (auto &[k, x] : R["cam"]["materiel"].items()) pilote.met(k, x["v"], x["auto"]);
	}

	/* ---------- analyse de la webcam ---------- */
	json analyse = {{"etat", "rien"}};
	std::atomic<bool> analyseStop{false}, photoVoulue{false};
	std::mutex vPhoto;
	std::condition_variable cPhoto;
	Photo photo;
	json camAvant; // pour revenir en arrière
	json materielAvant;
	bool prendsPhoto(Photo &p)
	{
		obs_source_t *s = nullptr;
		{ std::lock_guard l(verrou); if (pret && cam) s = obs_source_get_ref(cam); }
		if (!s) return false;
		obs_source_inc_showing(s);
		bool ok;
		{
			std::unique_lock l(vPhoto);
			photo = {};
			pourPhoto = s;
			photoVoulue = true;
			ok = cPhoto.wait_for(l, std::chrono::milliseconds(1500), [&] { return !photoVoulue; });
			photoVoulue = false;
			pourPhoto = nullptr;
			p = std::move(photo);
		}
		obs_source_dec_showing(s);
		obs_source_release(s);
		return ok && p.ok();
	}
	std::string lanceAnalyse()
	{
		{
			std::lock_guard l(verrou);
			if (!pret) return "Le moteur démarre, attends un instant.";
			if (analyseTourne) return "";
			if (enDirect() || enregistre()) return "Fais-le avant de streamer ou d'enregistrer : l'image va changer plusieurs fois.";
			if (!cam) return "Choisis d'abord ta caméra.";
			analyseTourne = true;
			camAvant = reg["cam"];
			analyse = {{"etat", "marche"}, {"texte", "Je regarde ta caméra"}, {"pct", 3}};
		}
		analyseStop = false;
		std::thread([this] {
			CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			try { analyseTout(); }
			catch (const std::exception &e) { blog(LOG_WARNING, "[Nacre Studio] analyse : %s", e.what()); std::lock_guard l(verrou); analyse = {{"etat", "erreur"}, {"texte", "L'analyse s'est arrêtée. Tes réglages n'ont pas changé."}}; }
			CoUninitialize();
			std::lock_guard l(verrou);
			if (analyseStop || analyse["etat"] == "marche") analyse = {{"etat", "rien"}};
			analyseTourne = false;
		}).detach();
		return "";
	}
	std::atomic<bool> analyseTourne{false};
	std::string gardeAnalyse()
	{
		{ std::lock_guard l(verrou); if (analyse["etat"] != "marche") analyse = {{"etat", "rien"}}; }
		return regle({{"cam", {{"analysee", true}}}});
	}
	std::string annuleAnalyse() // remet tout comme avant
	{
		analyseStop = true;
		for (int i = 0; i < 100 && analyseTourne; i++) Sleep(50); // on attend la fin propre avant de remettre
		if (camAvant.is_null()) return "";
		{
			json R = reglages();
			std::lock_guard l(vPilote);
			if (!materielAvant.is_null() && pilote.ouvre(R["cam"]["appareil"])) for (auto &[k, x] : materielAvant.items()) pilote.met(k, x["v"], x["auto"]);
		}
		json c = camAvant;
		c["analysee"] = true;
		{ std::lock_guard l(verrou); analyse = {{"etat", "rien"}}; reg["cam"]["materiel"] = json::object(); }
		return regle({{"cam", c}});
	}
	void analyseTout()
	{
		auto dit = [&](int pct, const char *t) { std::lock_guard l(verrou); analyse = {{"etat", "marche"}, {"texte", t}, {"pct", pct}}; };
		auto attends = [&](int ms) { for (; ms > 0 && !analyseStop; ms -= 50) Sleep(50); return !analyseStop; };
		auto regarde = [&](int n) { std::vector<Photo> v; for (int i = 0; i < n && !analyseStop; i++) { Photo p; if (prendsPhoto(p)) v.push_back(std::move(p)); Sleep(essai ? 10 : 45); } return mesurePhotos(v); };
		auto vit = [&] { Photo p; for (int i = 0; i < 8 && !analyseStop; i++) { if (prendsPhoto(p)) return true; attends(700); } return false; };
		json bilan = json::array();
		auto note = [&](const char *g, const std::string &t) { bilan.push_back({{"g", g}, {"t", t}}); };
		auto echec = [&](const char *t) { std::lock_guard l(verrou); analyse = {{"etat", "erreur"}, {"texte", t}}; };
		{ json m = materiel(); std::lock_guard l(verrou); materielAvant = m; }
		if (!vit()) { if (!analyseStop) echec("Ta caméra ne donne pas d'image. Ferme les logiciels qui s'en servent, puis recommence."); return; }

		/* 1. la bonne taille d'image */
		json c = reglages()["cam"];
		int h0;
		{ std::lock_guard l(verrou); h0 = cam ? obs_source_get_base_height(cam) : 0; }
		if (c["taille"] == "" && h0 < 1080) {
			dit(10, "Je cherche la meilleure taille d'image");
			std::string mieux;
			int mh = h0;
			for (auto &t : taillesCam()) { int a, b; if (sscanf(t.get<std::string>().c_str(), "%dx%d", &a, &b) == 2 && b <= 1080 && b > mh && a * 9 == b * 16) mh = b, mieux = t; }
			if (!mieux.empty()) {
				regle({{"cam", {{"taille", mieux}, {"fps", 30}}}});
				attends(2500);
				int h1;
				{ std::lock_guard l(verrou); h1 = cam ? obs_source_get_base_height(cam) : 0; }
				if (vit() && h1 == mh) note("fait", "Image passée en " + std::to_string(mh) + "p");
				else { regle({{"cam", {{"taille", ""}, {"fps", 0}}}}); attends(2500); }
			}
		}
		if (analyseStop) return;

		/* 2. la caméra elle-même : tout en automatique, le temps de se caler */
		json M = materiel();
		auto a = [&](const char *k) { return M.contains(k); };
		auto pose = [&](const char *k, long v, bool au) { return metMateriel(k, v, au).empty(); };
		if (!M.empty()) {
			dit(25, "Je laisse ta caméra se caler");
			if (a("courant") && M["courant"]["max"] >= 1 && M["courant"]["v"] != 1 && pose("courant", 1, false)) note("fait", "Scintillement des lampes coupé (50 Hz)");
			for (auto k : {"expo", "point", "blanc"}) if (a(k) && M[k]["peutAuto"].get<bool>() && !M[k]["auto"].get<bool>()) pose(k, M[k]["v"], true);
			attends(essai ? 300 : 2800);
		}
		dit(42, "Je cherche ton visage");
		Mesures m = regarde(9);
		if (!m.v.vu && !analyseStop) { dit(45, "Place-toi face à la caméra"); attends(essai ? 300 : 2500); m = regarde(9); }
		if (analyseStop) return;
		if (a("contrejour") && m.v.vu && m.fond > m.visage + .18f && M["contrejour"]["v"] == M["contrejour"]["min"]) {
			dit(52, "Il y a de la lumière derrière toi, je compense");
			if (pose("contrejour", M["contrejour"]["max"], false)) {
				attends(essai ? 200 : 1800);
				Mesures n = regarde(6);
				if (n.v.vu && n.visage > m.visage + .03f) m = n, note("fait", "Contre-jour compensé par la caméra");
				else pose("contrejour", M["contrejour"]["min"], false);
			}
		}
		if (analyseStop) return;

		/* 3. on fige ce qui bouge tout le temps, seulement si l'image reste aussi bonne */
		if (m.v.vu) {
			dit(62, "Je fige la mise au point");
			for (auto [k, texte] : {std::pair{"point", "Mise au point bloquée sur toi"}, std::pair{"blanc", "Couleurs bloquées : ton écran ne les change plus"}}) {
				json x = materiel();
				if (!x.contains(k) || !x[k]["auto"].get<bool>() || !x[k]["peutMain"].get<bool>()) continue;
				if (!pose(k, x[k]["v"], false)) continue;
				attends(essai ? 200 : 900);
				Mesures n = regarde(6);
				float d = 0;
				for (int i = 0; i < 3; i++) d = std::max(d, std::fabs((n.peau[i] - n.visage) - (m.peau[i] - m.visage)));
				if (n.v.vu && n.flou > m.flou * .72f && d < .05f) { m = n; note("fait", texte); }
				else pose(k, x[k]["v"], true);
				if (analyseStop) return;
			}
		}

		/* 4. calcul des réglages */
		dit(80, "Je règle la lumière et les couleurs");
		int L, H;
		{ std::lock_guard l(verrou); if (!cam) return; L = obs_source_get_base_width(cam), H = obs_source_get_base_height(cam); }
		c = reglages()["cam"];
		Reglage r = calcule(m, L, H, c["forme"]);
		if (c["envers"] && m.v.vu) r.dy = -r.dy; // le cadrage se compte après retournement
		json n = {{"lum", r.lum}, {"contraste", r.contraste}, {"ombres", r.ombres}, {"satur", r.satur}, {"temp", r.temp}, {"teinte", r.teinte}, {"nettete", r.nettete}, {"analysee", true}};
		if (m.v.vu) n["zoom"] = r.zoom, n["dx"] = r.dx, n["dy"] = r.dy;
		for (auto &[k, v] : n.items()) if (v.is_number()) v = (int)std::lround(v.get<double>());
		n["base"] = json::object();
		for (auto k : {"lum", "contraste", "ombres", "satur", "temp", "teinte", "nettete"}) n["base"][k] = n[k];
		if (analyseStop) return;
		regle({{"cam", n}});
		if (!m.v.vu) note("conseil", "Je n'ai pas vu ton visage : je n'ai pas touché au cadrage. Mets-toi face à la caméra et recommence.");
		else {
			note(r.zoom > 107 || std::fabs(r.dx) > 8 ? "fait" : "ok", r.zoom > 107 || std::fabs(r.dx) > 8 ? "Cadré sur toi" : "Tu es bien cadré");
			if (m.v.combien > 1) note("conseil", "Il y a plusieurs visages. J'ai pris le plus grand.");
		}
		if (r.lum > 5 || r.ombres > 5) note("fait", m.fond > m.visage + .18f ? "Visage éclairci sans brûler le fond" : "Visage éclairci");
		else if (r.lum < -5) note("fait", "Image trop claire, adoucie");
		else if (m.v.vu) note("ok", "Bonne lumière sur ton visage");
		if (r.temp || r.teinte) note("fait", r.temp < 0 ? "Image trop jaune, corrigée" : r.temp > 0 ? "Image trop bleue, corrigée" : "Couleurs corrigées");
		else if (m.v.vu) note("ok", "Couleurs naturelles");
		if (m.visage < .27f || (m.bruit > .018f && r.lum > 5)) note("conseil", "Il fait sombre. Une lampe devant toi, derrière l'écran, changera plus que tous les réglages.");
		else if (m.fond > m.visage + .25f) note("conseil", "Une fenêtre ou une lampe est derrière toi. Tourne-toi ou ferme le rideau.");
		if (m.v.vu && m.flou < .07f && m.bruit < .02f) note("conseil", "Ton visage est flou. Essuie l'objectif et recule un peu.");
		if (m.vacille > .012f) note("conseil", a("courant") ? "L'image scintille encore. Change d'ampoule ou éloigne la lampe." : "L'image scintille. Essaie 50 Hz dans les réglages de ta caméra.");
		if (m.v.vu && std::fabs(m.v.pente) > 5 && std::fabs(m.v.pente) < 25) note("conseil", "Ta caméra ou ta tête est penchée. Redresse la caméra si besoin.");
		blog(LOG_INFO, "[Nacre Studio] analyse : visage %d (%.2f) lumiere %.2f fond %.2f grain %.3f nettete %.2f scintillement %.3f", m.v.vu, m.v.sur, m.visage, m.fond, m.bruit, m.flou, m.vacille);
		std::lock_guard l(verrou);
		analyse = {{"etat", "fini"}, {"pct", 100}, {"vu", m.v.vu}, {"bilan", bilan}};
	}

	// Tailles que la caméra propose vraiment
	json taillesCam()
	{
		std::lock_guard l(verrou);
		json r = json::array();
		obs_properties_t *p = cam && !essai ? obs_source_properties(cam) : nullptr;
		if (auto q = p ? obs_properties_get(p, "resolution") : nullptr)
			for (size_t i = 0; i < obs_property_list_item_count(q); i++) r.push_back(obs_property_list_item_string(q, i));
		obs_properties_destroy(p);
		return r;
	}
	std::string reglagesPilote()
	{
		std::lock_guard l(verrou);
		if (!cam || essai) return "Choisis d'abord ta caméra.";
		obs_properties_t *p = obs_source_properties(cam);
		if (auto q = obs_properties_get(p, "video_config")) obs_property_button_clicked(q, cam);
		obs_properties_destroy(p);
		return "";
	}
	std::vector<std::pair<std::string, std::string>> liste(const char *src, const char *prop)
	{
		std::vector<std::pair<std::string, std::string>> r;
		obs_properties_t *p = obs_get_source_properties(src);
		if (!p) return r;
		if (auto q = obs_properties_get(p, prop))
			for (size_t i = 0; i < obs_property_list_item_count(q); i++)
				if (auto v = obs_property_list_item_string(q, i); v && *v && !obs_property_list_item_disabled(q, i)) r.push_back({v, obs_property_list_item_name(q, i)});
		obs_properties_destroy(p);
		return r;
	}
	// Cherche un appareil GoXLR par le début de son nom ("Broadcast Stream Mix", "Chat Mic"…)
	std::string goxlrId(const char *src, std::string debut)
	{
		for (auto &[id, nom] : liste(src, "device_id")) {
			std::string n = nom;
			std::transform(n.begin(), n.end(), n.begin(), ::tolower);
			if (n.rfind(debut, 0) == 0 && n.find("goxlr") != std::string::npos) return id;
		}
		return "";
	}
	obs_source_t *son(const char *type, const char *nom, const std::string &id, int pistes, int vol)
	{
		auto s = cree(type, nom, Donnees().t("device_id", id));
		if (!s) return s;
		obs_source_set_audio_mixers(s, pistes);
		obs_source_set_volume(s, (float)std::pow(vol / 100.0, 3));
		return s;
	}
	static void niveau(void *p, const float *, const float *crete, const float *)
	{
		float m = std::max(crete[0], crete[1]);
		((std::atomic<float> *)p)->store(std::isfinite(m) ? std::max(m, -60.f) : -60.f);
	}
	void construit()
	{
		auto &J = reg["jeu"], &S = reg["son"];
		std::string type = J["type"];
		if (essai) type = "mire";
		if (type == "mire") jeu = cree("nacre_mire", "Jeu", Donnees());
		else if (type == "ecran") {
			jeu = cree("monitor_capture", "Jeu", Donnees().t("monitor_id", ecranDefaut(J["ecran"])));
		} else if (type == "carte") jeu = cree("dshow_input", "Jeu", Donnees().t("video_device_id", J["appareil"]).t("last_video_device_id", J["appareil"]).b("hw_decode", true));
		else jeu = cree("game_capture", "Jeu", Donnees().t("capture_mode", "any_fullscreen").b("anti_cheat_hook", true).n("hook_rate", 1));
		majCam();
		alertes = cree("nacre_alerte", "Alertes", Donnees());
		if (alertes) obs_source_set_audio_mixers(alertes, 1);
		fond = cree("image_source", "Fond", Donnees().t("file", u8(fs::absolute(L"../../data/fond.png").wstring())));
		for (int i = 0; i < 4; i++) sc[i] = obs_scene_create(IDS[i]), sv[i] = obs_scene_create((std::string(IDS[i]) + " debout").c_str());
		placeTout();

		// Son. Piste 1 : ce que le public entend. Pistes 2 à 4 : sons séparés, pour le montage.
		int vm1 = S["volMicro"], vp = S["volPc"];
		std::string bsm = S["nacre"] ? goxlrId("wasapi_input_capture", "broadcast stream mix") : "";
		goxlr = !bsm.empty();
		if (goxlr) {
			mix = son("wasapi_input_capture", "Mix du stream", bsm, 1, 100);
			if (auto x = goxlrId("wasapi_input_capture", "chat mic"); !x.empty()) mic = son("wasapi_input_capture", "Micro", x, 2, 100);
			if (auto x = goxlrId("wasapi_output_capture", "game"); !x.empty()) pc = son("wasapi_output_capture", "Jeu (son)", x, 4, 100);
			if (auto x = goxlrId("wasapi_output_capture", "chat"); !x.empty()) vocal = son("wasapi_output_capture", "Vocal", x, 8, 100);
		} else {
			mic = son("wasapi_input_capture", "Micro", S["micro"], 1 | 2, vm1);
			pc = son("wasapi_output_capture", "Son du PC", "default", 1 | 4, vp);
			if (mic && S["bruit"]) {
				auto f = obs_source_create("noise_suppress_filter_v2", "Bruit", Donnees().t("method", "rnnoise"), nullptr);
				if (f) { obs_source_filter_add(mic, f); obs_source_release(f); }
			}
		}
		if (jeu && type == "carte") obs_source_set_audio_mixers(jeu, J["son"] ? 1 | 4 : 0);
		int canal = 1;
		for (auto s : {mix, mic, pc, vocal}) if (s) obs_set_output_source(canal++, s);
		vm = obs_volmeter_create(OBS_FADER_LOG);
		vx = obs_volmeter_create(OBS_FADER_LOG);
		obs_volmeter_add_callback(vm, niveau, &nivMic);
		obs_volmeter_add_callback(vx, niveau, &nivMix);
		if (mic) obs_volmeter_attach_source(vm, mic); else if (mix) obs_volmeter_attach_source(vm, mix);
		if (goxlr ? mix : pc) obs_volmeter_attach_source(vx, goxlr ? mix : pc);
		transition = cree("fade_transition", "Fondu", Donnees());
		transitionV = cree("fade_transition", "Fondu debout", Donnees());
		for (int i = 0; i < 4; i++) if (scene == IDS[i]) { obs_transition_set(transition, obs_scene_get_source(sc[i])); obs_transition_set(transitionV, obs_scene_get_source(sv[i])); }
		obs_set_output_source(0, transition ? transition : obs_scene_get_source(sc[0]));
		coupe();
	}
	void demonte()
	{
		for (int i = 0; i < 6; i++) obs_set_output_source(i, nullptr);
		obs_volmeter_destroy(vm); obs_volmeter_destroy(vx);
		vm = vx = nullptr;
		nivMic = nivMix = -60;
		vise("");
		for (auto t : {&transition, &transitionV}) { if (*t) obs_transition_clear(*t); lib(*t); }
		places.clear();
		for (auto q : {sc, sv}) for (int i = 0; i < 4; i++) if (q[i]) { obs_source_remove(obs_scene_get_source(q[i])); obs_scene_release(q[i]); q[i] = nullptr; }
		for (auto &[k, x] : propres) lib(x);
		propres.clear();
		otePuis(fCam); otePuis(fFond); otePuis(fRetard);
		for (auto x : {&jeu, &cam, &alertes, &fond, &mic, &pc, &mix, &vocal}) lib(*x);
		obs_wait_for_destroy_queue();
	}
	bool occupe() { return !sorties.empty() || banc["etat"] == "marche"; }
	std::string regle(const json &patch)
	{
		std::lock_guard l(verrou);
		json av = reg;
		reg.merge_patch(patch);
		verifie();
		bool image = av["jeu"] != reg["jeu"] || av["son"] != reg["son"], webcam = av["cam"] != reg["cam"], place = av["scenes"] != reg["scenes"];
		bool taille = av["video"]["taille"] != reg["video"]["taille"] || av["video"]["fps"] != reg["video"]["fps"];
		if ((taille || av["jeu"]["type"] != reg["jeu"]["type"]) && vueD) { reg = av; return "Arrête d'abord la caméra pour TikTok."; }
		if (taille && occupe()) { reg = av; return "Arrête d'abord le direct et l'enregistrement."; }
		sauve();
		if (pret && taille) {
			demonte();
			if (!video()) { reg = av; sauve(); video(); construit(); return "Ta carte graphique refuse cette taille."; }
			construit();
		} else if (pret && image) {
			// Le volume seul se change sans rien couper.
			json a = av["son"], b = reg["son"];
			for (auto k : {"volMicro", "volPc"}) a.erase(k), b.erase(k);
			if (a == b && av["jeu"] == reg["jeu"]) {
				if (!goxlr) {
					if (mic) obs_source_set_volume(mic, (float)std::pow((int)reg["son"]["volMicro"] / 100.0, 3));
					if (pc) obs_source_set_volume(pc, (float)std::pow((int)reg["son"]["volPc"] / 100.0, 3));
				}
			} else { demonte(); construit(); }
		}
		if (pret && !taille && (webcam || place)) {
			bool avait = cam != nullptr;
			if (webcam) majCam();
			for (auto &k : IDS) for (auto &e : av["scenes"][k]) if (place) for (auto &n : reg["scenes"][k]) if (n["id"] == e["id"] && n["cible"] != e["cible"]) if (auto x = propres.find(e["id"]); x != propres.end()) { for (auto &[s, P] : places) if (auto q = P.find(x->first); q != P.end()) { obs_sceneitem_remove(q->second); P.erase(q); } lib(x->second); propres.erase(x); }
			if (place || avait != (cam != nullptr)) placeTout();
		}
		if (pret) coupe();
		return "";
	}
	void coupe()
	{
		bool pause = (scene == "pause" || scene == "fin") && reg["textes"]["microPause"];
		if (mic && !goxlr) obs_source_set_muted(mic, microCoupe || pause);
	}
	void montre(const std::string &s)
	{
		std::lock_guard l(verrou);
		for (int i = 0; i < 4; i++)
			if (s == IDS[i] && sc[i] && scene != s) {
				scene = s;
				obs_transition_start(transition, OBS_TRANSITION_MODE_AUTO, 250, obs_scene_get_source(sc[i]));
				obs_transition_start(transitionV, OBS_TRANSITION_MODE_AUTO, 250, obs_scene_get_source(sv[i]));
				coupe();
			}
	}

	/* ---------- encodeurs ---------- */
	Encodeur encVideo(const char *nom, int h, int debit, bool veutHevc, bool origine = false, int niv = -1, video_t *v = nullptr, int diviseur = 1)
	{
		const Niveau &n = NIVEAUX[niv < 0 ? (int)reg["perf"]["niveau"] : niv];
		Donnees d;
		const char *id;
		bool video = debit <= 0;
		if (nvenc) {
			veutHevc = veutHevc && hevc;
			id = veutHevc ? "obs_nvenc_hevc_tex" : "obs_nvenc_h264_tex";
			d.t("rate_control", video ? "CQP" : "CBR").n("keyint_sec", 2);
			if (video) d.n("cqp", origine ? 19 : n.cq - debit); // debit négatif : marge de qualité demandée
			else d.n("bitrate", debit).n("max_bitrate", debit);
			if (!origine) // une seule passe, sans analyse d'avance : même image à l'œil, bien moins de travail
				d.t("preset", video ? n.video : n.direct).t("tune", "hq").t("multipass", "disabled").b("lookahead", false).b("adaptive_quantization", true).n("bf", 2);
		} else {
			id = "obs_x264";
			d.t("rate_control", video ? "CRF" : "CBR").n("crf", 20).n("bitrate", debit).n("buffer_size", debit).n("keyint_sec", 2).t("preset", essai ? "ultrafast" : "veryfast").t("profile", "high");
		}
		auto e = obs_video_encoder_create(id, nom, d, nullptr);
		if (!e) return {};
		Encodeur r(e, obs_encoder_release);
		if (!v && h != H()) { obs_encoder_set_scaled_size(e, h * 16 / 9, h); obs_encoder_set_gpu_scale_type(e, OBS_SCALE_BICUBIC); }
		if (diviseur > 1) obs_encoder_set_frame_rate_divisor(e, diviseur);
		obs_encoder_set_video(e, v ? v : obs_get_video());
		return r;
	}
	Encodeur encSon(const char *nom, int piste, int debit)
	{
		auto e = obs_audio_encoder_create("ffmpeg_aac", nom, Donnees().n("bitrate", debit), piste, nullptr);
		if (!e) return {};
		obs_encoder_set_audio(e, obs_get_audio());
		return Encodeur(e, obs_encoder_release);
	}
	void branche(Sortie &s, Encodeur v, const std::vector<Encodeur> &a)
	{
		s.enc.push_back(v);
		obs_output_set_video_encoder(s.o, v.get());
		for (size_t i = 0; i < a.size(); i++) { s.enc.push_back(a[i]); obs_output_set_audio_encoder(s.o, a[i].get(), i); }
	}
	Sortie *trouve(const std::string &id) { for (auto &s : sorties) if (s->id == id) return s.get(); return nullptr; }
	bool enDirect() { for (auto &s : sorties) if (s->id.rfind("live-", 0) == 0) return true; return false; }
	bool enregistre() { return trouve("rec"); }
	std::string lance(std::unique_ptr<Sortie> s)
	{
		if (!s->o) return "Le moteur a refusé de créer « " + s->nom + " ».";
		derniere.erase(s->id);
		Sortie *p = s.get();
		if (!obs_output_start(p->o)) {
			const char *e = obs_output_get_last_error(p->o);
			blog(LOG_ERROR, "[Nacre Studio] %s : %s", p->nom.c_str(), e ? e : "?");
			std::string m = nvenc ? "La carte graphique a refusé de fabriquer la vidéo. Ferme les autres logiciels qui enregistrent, puis réessaie." : "La vidéo n'a pas pu démarrer.";
			if (p->id == "rec" || p->id == "cam" || p->id == "jeu") m += " Vérifie aussi le dossier des vidéos.";
			return m;
		}
		sorties.push_back(std::move(s));
		return "";
	}

	/* ---------- direct ---------- */
	std::atomic<bool> aLive{false}, aVideo{false};
	obs_view_t *vueD = nullptr; // image debout, calculée seulement quand TikTok s'en sert
	video_t *videoD = nullptr;
	video_t *debout()
	{
		if (!videoD) {
			vueD = obs_view_create();
			obs_view_set_source(vueD, 0, transitionV);
			auto o = infos(1920, true);
			videoD = obs_view_add2(vueD, &o);
		}
		return videoD;
	}
	void libereDebout()
	{
		if (!vueD) return;
		obs_view_set_source(vueD, 0, nullptr);
		obs_view_remove(vueD);
		obs_view_destroy(vueD);
		vueD = nullptr, videoD = nullptr;
	}
	// Caméra virtuelle pour TikTok LIVE Studio
	std::string cameraTk(bool on, bool direct = false)
	{
		std::lock_guard l(verrou);
		if (!pret) return "Le moteur démarre, attends un instant.";
		auto s = trouve("camtk");
		if (!on) { if (s) { s->voulu = true; obs_output_stop(s->o); } return ""; }
		if (s) { if (direct) s->id = "live-tk"; return ""; }
		if (trouve("live-tk")) return "";
		if (!camVirtuelle) return "Installe d'abord la caméra pour TikTok, dans Plateformes.";
		auto n = std::make_unique<Sortie>("virtualcam_output", direct ? "live-tk" : "camtk", "TikTok", nullptr);
		n->seule = !direct;
		video_t *v = debout();
		if (!n->o || !v) return "La caméra pour TikTok n'a pas démarré.";
		obs_output_set_media(n->o, v, obs_get_audio());
		if (!obs_output_start(n->o)) { libereDebout(); return "La caméra pour TikTok n'a pas démarré. Ferme OBS s'il utilise sa caméra virtuelle."; }
		sorties.push_back(std::move(n));
		return "";
	}
	std::string direct(bool on)
	{
		std::lock_guard l(verrou);
		if (!on) {
			for (auto &s : sorties) if (s->id.rfind("live-", 0) == 0) {
				if (s->seule) { s->id = "camtk"; continue; } // allumée avant le direct : elle reste
				s->voulu = true;
				obs_output_stop(s->o);
			}
			return "";
		}
		if (!pret) return "Le moteur démarre, attends un instant.";
		if (enDirect()) return "";
		if (banc["etat"] == "marche") return "Un test est en cours.";
		auto &V = reg["live"];
		struct D { const char *id, *nom; };
		std::vector<D> cibles;
		for (D d : {D{"tw", "Twitch"}, D{"yt", "YouTube"}, D{"autre", "Autre site"}}) if (V[d.id]["on"] && aCle(d.id)) cibles.push_back(d);
		bool tk = V["tk"]["on"], tkCle = tk && V["tk"]["mode"] == "cle";
		if (tkCle && aCle("tk")) cibles.push_back({"tk", "TikTok"});
		if (cibles.empty() && !(tk && !tkCle)) return "Ajoute d'abord la clé d'une plateforme.";
		Encodeur commun, son160 = encSon("Son du direct", 0, 160);
		std::string err;
		int partis = 0;
		bool deux = V["tw"]["on"] && aCle("tw") && V["yt"]["on"] && aCle("yt");
		for (D d : cibles) {
			auto &P = V[d.id];
			std::string id = d.id;
			int debit = (int)P["debit"] * 1000, h = std::min(id == "yt" ? (int)P["taille"] : 1080, H());
			// YouTube seul, ou vidéo à part : HEVC, plus belle à débit égal. Sinon la même vidéo sert à tous.
			Encodeur e;
			if (id == "tk") e = debout() ? encVideo("Vidéo TikTok", 1920, debit, false, false, -1, debout()) : nullptr;
			else if (id == "yt" && (V["separe"] || !deux || h != 1080)) e = encVideo("Vidéo YouTube", h, debit, true);
			else if (id == "autre" && commun == nullptr) e = commun = encVideo("Vidéo du direct", h, debit, false);
			else if (id == "tw") e = commun = encVideo("Vidéo du direct", h, debit, false);
			else e = commun;
			if (id == "autre" || id == "tk") { std::string u = P["url"]; if (u.rfind("rtmp://", 0) && u.rfind("rtmps://", 0)) { err = "L'adresse de " + std::string(d.nom) + " doit commencer par rtmp:// ou rtmps://."; continue; } }
			std::string k = secret(id);
			if (!e || k.empty()) { err = k.empty() ? "La clé " + std::string(d.nom) + " est illisible. Colle-la à nouveau." : "La vidéo n'a pas pu démarrer."; continue; }
			Donnees o;
			o.b("dyn_bitrate", true).b("new_socket_loop_enabled", true).n("drop_threshold_ms", 900).n("pframe_drop_threshold_ms", 1200);
			auto s = std::make_unique<Sortie>("rtmp_output", "live-" + id, d.nom, o);
			Donnees sv;
			if (id == "autre" || id == "tk") sv.t("server", P["url"]);
			else sv.t("service", id == "tw" ? "Twitch" : "YouTube - RTMPS").t("server", id == "tw" ? "auto" : "rtmps://a.rtmps.youtube.com:443/live2");
			sv.t("key", k);
			SecureZeroMemory(k.data(), k.size());
			s->svc = obs_service_create(id == "autre" || id == "tk" ? "rtmp_custom" : "rtmp_common", d.nom, sv, nullptr);
			if (!s->o || !s->svc) { err = "Le moteur a refusé " + std::string(d.nom) + "."; continue; }
			obs_output_set_service(s->o, s->svc);
			obs_output_set_reconnect_settings(s->o, 25, 2);
			branche(*s, e, {son160});
			std::string r = lance(std::move(s));
			if (r.empty()) partis++; else err = r;
		}
		if (tk && !tkCle) { auto r = cameraTk(true, true); if (r.empty()) partis++; else err = r; }
		if (partis && V["enregistrer"] && !enregistre()) { auto r = enregistrement(true); if (!r.empty()) err = r; }
		return partis ? (err.empty() ? "" : "!" + err) : err;
	}

	/* ---------- enregistrement ---------- */
	fs::path dossier()
	{
		std::string d = reg["video"]["dossier"];
		return d.empty() ? dossierWin(FOLDERID_Videos) / L"Nacre Studio" : fs::path(large(d));
	}
	double libreGo()
	{
		std::error_code e;
		fs::path p = dossier();
		while (!p.empty() && !fs::exists(p, e) && p != p.parent_path()) p = p.parent_path();
		auto s = fs::space(p, e);
		return e ? -1 : s.available / 1e9;
	}
	obs_view_t *vues[2] = {};
	video_t *vue(int i, obs_source_t *s, int h)
	{
		vues[i] = obs_view_create();
		obs_view_set_source(vues[i], 0, s);
		auto o = infos(h);
		return obs_view_add2(vues[i], &o);
	}
	obs_scene_t *scSeule[2] = {};
	std::string enregistrement(bool on)
	{
		std::lock_guard l(verrou);
		if (!on) {
			for (auto &s : sorties) if (s->id == "rec" || s->id == "cam" || s->id == "jeu") { s->voulu = true; obs_output_stop(s->o); }
			return "";
		}
		if (!pret) return "Le moteur démarre, attends un instant.";
		if (enregistre() || trouve("cam") || trouve("jeu")) return "";
		if (banc["etat"] == "marche") return "Un test est en cours.";
		auto &V = reg["video"];
		std::string nom = nomFichier(V["nom"]);
		fs::path d = dossier();
		std::string base;
		if (nom.empty()) { char t[40]; time_t n = time(nullptr); strftime(t, sizeof t, "Vidéo %Y-%m-%d %Hh%M", localtime(&n)); base = t; }
		else { d /= large(nom); char t[24]; sprintf(t, " - épisode %02d", (int)V["episode"]); base = nom + t; }
		std::error_code e;
		fs::create_directories(d, e);
		if (e) return "Impossible d'écrire dans le dossier des vidéos.";
		double go = libreGo();
		if (go >= 0 && go < 3) return "Il reste moins de 3 Go sur le disque. Fais de la place avant d'enregistrer.";
		std::string b2 = base;
		for (int i = 2; fs::exists(d / large(b2 + ".mp4"), e); i++) b2 = base + " (" + std::to_string(i) + ")";
		auto chemin = [&](const char *plus) { return u8((d / large(b2 + plus + ".mp4")).wstring()); };
		std::vector<Encodeur> a = {encSon("Mix", 0, 320)};
		if (reg["son"]["pistes"]) {
			if (mic) a.push_back(encSon("Micro", 1, 192));
			if (pc) a.push_back(encSon("Jeu", 2, 192));
			if (vocal) a.push_back(encSon("Vocal", 3, 160));
		}
		auto s = std::make_unique<Sortie>("mp4_output", "rec", "La vidéo", Donnees().t("path", chemin("")));
		s->fichier = chemin("");
		Encodeur v = encVideo("Vidéo gardée", H(), 0, true);
		if (!v || !s->o) return "La vidéo n'a pas pu démarrer.";
		branche(*s, v, a);
		std::string r = lance(std::move(s));
		if (!r.empty()) return r;
		reperes = 0;
		// Fichiers en plus, pour le montage
		for (int i = 0; i < 2; i++) {
			if (!V[i ? "jeuSeul" : "camSeule"]) continue;
			obs_source_t *x = i ? jeu : cam;
			if (!x) continue;
			int h = i ? H() : std::min(1080, H());
			auto q = infos(h);
			scSeule[i] = obs_scene_create_private("seul");
			int ol = L(), oh = H();
			(void)ol; (void)oh;
			auto it = obs_scene_add(scSeule[i], x);
			vec2 p, bb;
			vec2_set(&p, q.base_width / 2.f, q.base_height / 2.f);
			vec2_set(&bb, (float)q.base_width, (float)q.base_height);
			obs_sceneitem_set_alignment(it, OBS_ALIGN_CENTER);
			obs_sceneitem_set_pos(it, &p);
			obs_sceneitem_set_bounds_type(it, OBS_BOUNDS_SCALE_INNER);
			obs_sceneitem_set_bounds(it, &bb);
			video_t *vv = vue(i, obs_scene_get_source(scSeule[i]), h);
			auto s2 = std::make_unique<Sortie>("mp4_output", i ? "jeu" : "cam", i ? "Le jeu seul" : "La caméra seule", Donnees().t("path", chemin(i ? " - jeu seul" : " - caméra")));
			s2->fichier = chemin(i ? " - jeu seul" : " - caméra");
			Encodeur v2 = vv ? encVideo(i ? "Jeu seul" : "Caméra seule", h, 0, true, false, -1, vv, i ? 1 : 2) : nullptr;
			if (v2) { branche(*s2, v2, {encSon(i ? "Jeu" : "Micro", i ? 2 : 1, 192)}); r = lance(std::move(s2)); }
			if (!v2 || !r.empty()) { alerte = "La vidéo principale enregistre, mais pas le fichier en plus."; libereVue(i); }
		}
		return "";
	}
	void libereVue(int i)
	{
		if (vues[i]) { obs_view_set_source(vues[i], 0, nullptr); obs_view_remove(vues[i]); obs_view_destroy(vues[i]); vues[i] = nullptr; }
		if (scSeule[i]) { obs_scene_release(scSeule[i]); scSeule[i] = nullptr; }
	}
	std::string repere()
	{
		std::lock_guard l(verrou);
		auto s = trouve("rec");
		if (!s) return "Le repère se pose pendant un enregistrement.";
		calldata_t c = {};
		std::string n = "Repère " + std::to_string(++reperes);
		calldata_set_string(&c, "chapter_name", n.c_str());
		proc_handler_call(obs_output_get_proc_handler(s->o), "add_chapter", &c);
		calldata_free(&c);
		return "";
	}
	// Garde en mémoire les dernières secondes, avec l'encodeur déjà au travail : aucun effort en plus pour la carte.
	void relecture()
	{
		int sec = reg["video"]["replay"];
		Sortie *src = trouve("rec");
		if (!src) for (auto &s : sorties) if (s->id.rfind("live-", 0) == 0 && s->id != "live-tk" && !s->enc.empty()) { src = s.get(); break; }
		auto r = trouve("replay");
		if (r && (!src || !sec)) { if (!r->voulu) { r->voulu = true; obs_output_stop(r->o); } return; }
		if (r && src->enc[0] != r->enc[0] && !r->voulu) { r->voulu = true; obs_output_stop(r->o); return; } // on change de vidéo source
		if (r || !src || !sec || src->etat != MARCHE || src->voulu) return;
		std::error_code e;
		fs::create_directories(dossier() / L"Bons moments", e);
		Donnees d;
		d.n("max_time_sec", sec).n("max_size_mb", 1024).t("directory", u8((dossier() / L"Bons moments").wstring())).t("format", "Moment %CCYY-%MM-%DD %hhh%mm %sss").t("extension", "mp4").b("allow_spaces", true);
		auto s = std::make_unique<Sortie>("replay_buffer", "replay", "Les bons moments", d);
		if (!s->o) return;
		std::vector<Encodeur> a(src->enc.begin() + 1, src->enc.end());
		branche(*s, src->enc[0], a);
		auto err = lance(std::move(s));
		if (!err.empty()) { reg["video"]["replay"] = 0; alerte = "Les bons moments ne sont pas disponibles cette fois."; }
	}
	std::string moment()
	{
		std::lock_guard l(verrou);
		auto s = trouve("replay");
		if (!s || s->etat != MARCHE) return "Lance d'abord le direct ou l'enregistrement.";
		calldata_t c = {};
		proc_handler_call(obs_output_get_proc_handler(s->o), "save", &c);
		calldata_free(&c);
		return "";
	}

	/* ---------- surveillance (4 fois par seconde) ---------- */
	uint32_t p0 = 0, r0 = 0;
	double pertes = 0;
	ULONGLONG tPertes = 0, tMes = 0;
	static std::string clair(const Sortie &s)
	{
		if (s.id.rfind("live-", 0) == 0) switch (s.code) {
			case OBS_OUTPUT_BAD_PATH: return s.nom + " : l'adresse n'est pas bonne.";
			case OBS_OUTPUT_CONNECT_FAILED: return s.nom + " ne répond pas. Vérifie ta connexion Internet.";
			case OBS_OUTPUT_INVALID_STREAM: return s.nom + " refuse la clé. Copie-la à nouveau depuis le site.";
			case OBS_OUTPUT_DISCONNECTED: return s.nom + " a coupé la connexion.";
			case OBS_OUTPUT_ENCODE_ERROR: return s.nom + " : la carte graphique a arrêté de fabriquer la vidéo.";
			default: return s.nom + " s'est arrêté.";
		}
		if (s.code == OBS_OUTPUT_NO_SPACE) return s.nom + " : le disque est plein.";
		return s.nom + " s'est arrêtée toute seule. Ce qui est déjà filmé est gardé.";
	}
	void tourne()
	{
		std::lock_guard l(verrou);
		if (!pret) return;
		ULONGLONG t = GetTickCount64();
		for (size_t i = 0; i < sorties.size();) {
			auto &s = *sorties[i];
			if (s.id.rfind("live-", 0) == 0 && t - s.tOctets > 2000) {
				ULONGLONG o = obs_output_get_total_bytes(s.o);
				if (s.tOctets && o >= s.octets) s.debit = (o - s.octets) * 8.0 / (t - s.tOctets) / 1000;
				s.octets = o, s.tOctets = t;
			}
			if (s.etat != FINI || obs_output_active(s.o)) { i++; continue; }
			if (s.code != OBS_OUTPUT_SUCCESS && !s.voulu) derniere[s.id] = clair(s);
			if (s.id == "rec") {
				dernierFichier = s.fichier;
				if (t - s.debut > 10000 && !std::string(reg["video"]["nom"]).empty()) { reg["video"]["episode"] = (int)reg["video"]["episode"] + 1; sauve(); }
				if (!s.voulu) enregistrement(false);
			}
			int v = s.id == "cam" ? 0 : s.id == "jeu" ? 1 : -1;
			sorties.erase(sorties.begin() + i);
			if (v >= 0) libereVue(v);
			bool d = false;
			for (auto &x : sorties) d |= x->id == "live-tk" || x->id == "camtk";
			if (!d) libereDebout();
		}
		aLive = enDirect(), aVideo = enregistre();
		if (materielAPoser && t > materielAPoser) { materielAPoser = 0; std::thread([this] { CoInitializeEx(nullptr, COINIT_MULTITHREADED); poseMateriel(); CoUninitialize(); }).detach(); }
		if (t - aVoulu > 3000 && cibleSrc) vise("");
		if (banc["etat"] != "marche") relecture();
		if (t - tPertes > 5000) {
			uint32_t p = video_output_get_skipped_frames(obs_get_video()) + obs_get_lagged_frames(), r = obs_get_total_frames();
			pertes = r > r0 && p >= p0 ? 100.0 * (p - p0) / (r - r0) : 0;
			p0 = p, r0 = r, tPertes = t;
			double go = enregistre() ? libreGo() : 99;
			if (go >= 0 && go < 1) { enregistrement(false); derniere["rec"] = "Le disque est presque plein : j'ai arrêté et gardé ta vidéo."; }
		}
		if (t - tMes > 1000 && banc["etat"] != "marche") { tMes = t; cpu = mesure.cpu(); encU = mesure.encodeur(); gpuU = mesure.gpu(); }
	}
	json etat()
	{
		if (!pret) { // pendant le démarrage : on répond sans attendre le moteur
			json j = {{"pret", false}, {"erreurDepart", erreurDepart}, {"scene", "jeu"}, {"goxlr", false}, {"nacre", -1}, {"nvenc", false}, {"hevc", false}, {"reperes", 0}, {"alerte", ""}, {"banc", {{"etat", "rien"}}}, {"cpu", 0.0}, {"encodeur", -1}, {"gpu", -1}, {"pertes", 0.0}, {"coupe", false}, {"nivMic", -60}, {"nivMix", -60}, {"dernier", ""}, {"dossier", ""}, {"disque", -1}, {"jeuVu", false}, {"camVue", false}, {"erreurs", json::object()}, {"sorties", json::array()}, {"reg", regDepart}};
			j["cles"] = {{"tw", aCle("tw")}, {"yt", aCle("yt")}, {"autre", aCle("autre")}, {"tk", aCle("tk")}};
			j["iaFond"] = j["camVirtuelle"] = false;
			j["analyse"] = {{"etat", "rien"}};
			return j;
		}
		std::lock_guard l(verrou);
		json j = {{"pret", true}, {"erreurDepart", erreurDepart}, {"scene", scene}, {"goxlr", goxlr}, {"nacre", (int)nacre}, {"nvenc", nvenc}, {"hevc", hevc}, {"reperes", reperes}, {"alerte", alerte}, {"banc", banc}, {"cpu", cpu}, {"encodeur", encU}, {"gpu", gpuU}, {"pertes", pertes},
			  {"coupe", goxlr ? nacre == 1 : microCoupe}, {"nivMic", nivMic.load()}, {"nivMix", nivMix.load()}, {"dernier", dernierFichier}, {"dossier", u8(dossier().wstring())}, {"disque", libreGo()}};
		j["cles"] = {{"tw", aCle("tw")}, {"yt", aCle("yt")}, {"autre", aCle("autre")}, {"tk", aCle("tk")}};
		j["jeuVu"] = jeu && obs_source_get_width(jeu) > 0;
		j["camVue"] = cam && obs_source_get_width(cam) > 0;
		j["analyse"] = analyse;
		j["iaFond"] = iaFond;
		j["camVirtuelle"] = camVirtuelle;
		j["erreurs"] = derniere;
		j["sorties"] = json::array();
		for (auto &s : sorties) {
			json x = {{"id", s->id}, {"nom", s->nom}, {"etat", (int)s->etat}, {"fin", s->voulu}, {"depuis", (GetTickCount64() - s->debut) / 1000}};
			if (s->id.rfind("live-", 0) == 0) {
				int tot = obs_output_get_total_frames(s->o);
				x["debit"] = std::round(s->debit * 10) / 10;
				x["perdu"] = tot ? 100.0 * obs_output_get_frames_dropped(s->o) / tot : 0.0;
				x["bouchon"] = obs_output_get_congestion(s->o);
			}
			j["sorties"].push_back(x);
		}
		j["reg"] = reg;
		return j;
	}
	json appareils()
	{
		std::lock_guard l(verrou);
		json j = {{"cameras", json::array()}, {"ecrans", json::array()}, {"micros", json::array()}, {"fenetres", json::array()}};
		if (!pret) return j;
		auto f = [&](const char *k, const char *s, const char *p) { j[k] = json::array(); for (auto &[id, n] : liste(s, p)) if (id != "DUMMY") j[k].push_back({{"id", id}, {"nom", n}}); };
		f("cameras", "dshow_input", "video_device_id");
		f("ecrans", "monitor_capture", "monitor_id");
		f("fenetres", "window_capture", "window");
		f("micros", "wasapi_input_capture", "device_id");
		return j;
	}

	/* ---------- test du PC : de vrais essais, avant et après optimisation ---------- */
	std::string lanceBanc(int duree)
	{
		{
			std::lock_guard l(verrou);
			if (occupe()) return "Arrête d'abord le direct et l'enregistrement.";
			if (!pret) return "Le moteur n'est pas prêt.";
			banc = {{"etat", "marche"}, {"etape", 0}, {"total", 3}, {"essais", json::array()}};
		}
		bancStop = false;
		std::thread([this, duree] {
			auto fin = [&](const char *e, int choix) { std::lock_guard l(verrou); banc["etat"] = e; banc["choix"] = choix; if (choix >= 0) { reg["perf"]["niveau"] = choix; sauve(); } };
			essaiBanc(-1, duree);
			int choix = -1;
			for (int n = 0; n < 4 && !bancStop; n++) {
				json r = essaiBanc(n, duree);
				if (r.is_null()) break;
				double e = r["encodeur"], p = r["pertes"];
				if (p < .5 && (e < 0 || e <= 75)) { choix = n; break; }
			}
			if (bancStop) fin("arrete", -1);
			else fin("fini", choix < 0 ? 3 : choix);
		}).detach();
		return "";
	}
	json essaiBanc(int niv, int duree)
	{
		std::vector<std::unique_ptr<Sortie>> s;
		fs::path tmp = dossier() / L"test-nacre-studio.mp4";
		std::error_code ec;
		fs::create_directories(dossier(), ec);
		uint32_t s0, l0, t0;
		{
			std::lock_guard l(verrou);
			banc["etape"] = (int)banc["etape"] + 1;
			banc["total"] = std::max(2, (int)banc["etape"]);
			bool o = niv < 0;
			auto &V = reg["live"];
			auto a = encSon("test", 0, 160);
			auto un = [&](const char *type, Encodeur v, obs_data_t *d) {
				auto x = std::make_unique<Sortie>(type, "test", "Test", d);
				if (!v || !x->o) return;
				branche(*x, v, {a});
				if (obs_output_start(x->o)) s.push_back(std::move(x));
			};
			// Même travail dans les deux cas : un direct Twitch, un direct YouTube, une vidéo gardée.
			un("null_output", encVideo("t1", std::min(1080, H()), (int)V["tw"]["debit"] * 1000, false, o, std::max(0, niv)), nullptr);
			if (o || V["separe"]) un("null_output", encVideo("t2", std::min((int)V["yt"]["taille"], H()), (int)V["yt"]["debit"] * 1000, !o, o, std::max(0, niv)), nullptr);
			un("mp4_output", encVideo("t3", H(), 0, true, o, std::max(0, niv)), Donnees().t("path", u8(tmp.wstring())));
		}
		Sleep(2500); // le temps de prendre le rythme
		video_t *v = obs_get_video();
		s0 = video_output_get_skipped_frames(v), l0 = obs_get_lagged_frames(), t0 = obs_get_total_frames();
		mesure.cpu();
		double e = 0, g = 0;
		int n = 0, ne = 0;
		for (int i = 0; i < duree * 5 && !bancStop; i++) {
			Sleep(200);
			int x = mesure.encodeur(), y = mesure.gpu();
			if (x >= 0) e += x, ne++;
			if (y >= 0) g += y;
			n++;
		}
		double c = mesure.cpu();
		uint32_t tot = obs_get_total_frames() - t0, p = video_output_get_skipped_frames(v) - s0 + obs_get_lagged_frames() - l0;
		bool ok = s.size() >= (niv < 0 || reg["live"]["separe"] ? 3u : 2u);
		for (auto &x : s) if (x->etat == FINI) ok = false;
		for (auto &x : s) obs_output_stop(x->o);
		for (int i = 0; i < 100; i++) { bool a = false; for (auto &x : s) a |= obs_output_active(x->o); if (!a) break; Sleep(50); }
		double secs = duree + 2.5, taille = (double)fs::file_size(tmp, ec);
		if (ec) taille = 0;
		s.clear();
		fs::remove(tmp, ec);
		if (bancStop) return nullptr;
		json r = {{"niveau", niv}, {"nom", niv < 0 ? "Réglages d'origine d'OBS" : NIVEAUX[niv].nom}, {"encodeur", ne ? e / ne : -1.0}, {"gpu", ne ? g / n : -1.0}, {"cpu", c}, {"pertes", ok ? (tot ? 100.0 * p / tot : 100.0) : 100.0}, {"goHeure", taille / secs * 3600 / 1e9}, {"ok", ok}};
		std::lock_guard l(verrou);
		banc["essais"].push_back(r);
		return r;
	}

	/* ---------- aperçu : calculé seulement quand la fenêtre le demande ---------- */
	std::atomic<ULONGLONG> aVoulu{0};
	std::mutex aVerrou, vCible;
	std::string aImage;
	int aL = 0, aH = 0;
	std::string cible;               // ce que la fenêtre regarde : "" = le direct
	obs_source_t *cibleSrc = nullptr; // gardé vivant et « montré » tant qu'on le regarde
	obs_source_t *sourceCible(const std::string &c)
	{
		if (c == "cam" || c == "brut") return cam;
		if (c == "v") return transitionV;
		if (c.size() > 2 && c[1] == ':') for (int i = 0; i < 4; i++) if (c.substr(2) == IDS[i]) return obs_scene_get_source((c[0] == 'v' ? sv : sc)[i]);
		return nullptr;
	}
	void vise(const std::string &c)
	{
		obs_source_t *n = sourceCible(c);
		std::lock_guard l(vCible);
		if (c != cible) { std::lock_guard k(aVerrou); aImage.clear(); }
		cible = c;
		if (n == cibleSrc) return;
		if (n) { n = obs_source_get_ref(n); if (n) obs_source_inc_showing(n); }
		if (cibleSrc) { obs_source_dec_showing(cibleSrc); obs_source_release(cibleSrc); }
		cibleSrc = n;
	}
	std::atomic<obs_source_t *> pourPhoto{nullptr};
	bool image(const std::string &c, std::string &out, int &l, int &h)
	{
		aVoulu = GetTickCount64();
		{ std::lock_guard k(verrou); if (pret) vise(c); }
		std::lock_guard k(aVerrou);
		if (aImage.empty()) return false;
		out = aImage, l = aL, h = aH;
		return true;
	}

private:
	json cles;
	gs_texrender_t *aTex = nullptr;
	gs_stagesurf_t *aStage[2] = {};
	int aTour = 0, bL = 0, bH = 0;
	bool aPlein[2] = {};
	ULONGLONG aFait = 0;
	// Une photo brute de la caméra, avant tous les réglages, pour l'analyse
	gs_texrender_t *pTex = nullptr;
	void faisPhoto()
	{
		std::unique_lock g(vPhoto, std::try_to_lock);
		if (!g || !photoVoulue) return;
		obs_source_t *s = pourPhoto.load();
		int l = s ? obs_source_get_base_width(s) : 0, h = s ? obs_source_get_base_height(s) : 0;
		if (l > 1 && h > 1) {
			double k = std::min(1.0, 960.0 / l);
			int nl = std::max(2, (int)(l * k)), nh = std::max(2, (int)(h * k));
			if (!pTex) pTex = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
			gs_stagesurf_t *e = gs_stagesurface_create(nl, nh, GS_RGBA);
			gs_texrender_reset(pTex);
			gs_blend_state_push();
			gs_reset_blend_state();
			if (gs_texrender_begin(pTex, nl, nh)) {
				vec4 c;
				vec4_set(&c, 0, 0, 0, 1);
				gs_clear(GS_CLEAR_COLOR, &c, 0, 0);
				gs_ortho(0, (float)l, 0, (float)h, -100, 100);
				webcamBrute = true;
				obs_source_video_render(s);
				webcamBrute = false;
				gs_texrender_end(pTex);
				gs_stage_texture(e, gs_texrender_get_texture(pTex));
				uint8_t *d;
				uint32_t pas;
				if (gs_stagesurface_map(e, &d, &pas)) {
					photo.l = nl, photo.h = nh;
					photo.px.resize((size_t)nl * nh * 4);
					for (int y = 0; y < nh; y++) memcpy(photo.px.data() + (size_t)y * nl * 4, d + y * pas, nl * 4);
					gs_stagesurface_unmap(e);
				}
			}
			gs_blend_state_pop();
			gs_stagesurface_destroy(e);
		}
		photoVoulue = false;
		cPhoto.notify_all();
	}
	static void apercuRendu(void *p)
	{
		auto m = (Moteur *)p;
		if (m->photoVoulue) m->faisPhoto();
		ULONGLONG t = GetTickCount64();
		if (t - m->aVoulu > 700) { m->aPlein[0] = m->aPlein[1] = false; return; } // personne ne regarde : aucun travail
		if (t - m->aFait < 60) return;                                          // 15 images par seconde suffisent
		m->aFait = t;
		std::lock_guard g(m->vCible);
		obs_source_t *s = m->cibleSrc;
		bool brut = m->cible == "brut", camera = brut || m->cible == "cam", debout = !m->cible.empty() && m->cible[0] == 'v';
		if (!m->cible.empty() && !s) { std::lock_guard k(m->aVerrou); m->aImage.clear(); return; }
		int l = debout ? 1080 : m->L(), h = debout ? 1920 : m->H();
		if (camera) l = brut ? obs_source_get_base_width(s) : obs_source_get_width(s), h = brut ? obs_source_get_base_height(s) : obs_source_get_height(s);
		if (l < 1 || h < 1) return;
		double k = std::min(960.0 / l, (h > l ? 760.0 : 540.0) / h);
		int nl = std::max(2, (int)(l * k + .5)), nh = std::max(2, (int)(h * k + .5));
		if (nl != m->bL || nh != m->bH) {
			for (auto &x : m->aStage) { gs_stagesurface_destroy(x); x = gs_stagesurface_create(nl, nh, GS_RGBA); }
			m->bL = nl, m->bH = nh, m->aPlein[0] = m->aPlein[1] = false;
		}
		if (!m->aTex) m->aTex = gs_texrender_create(GS_RGBA, GS_ZS_NONE);
		gs_texrender_reset(m->aTex);
		gs_blend_state_push();
		gs_reset_blend_state();
		if (gs_texrender_begin(m->aTex, nl, nh)) {
			vec4 c;
			camera ? vec4_set(&c, .16f, .155f, .2f, 1) : vec4_set(&c, 0, 0, 0, 1);
			gs_clear(GS_CLEAR_COLOR, &c, 0, 0);
			gs_ortho(0, (float)l, 0, (float)h, -100, 100);
			webcamBrute = brut;
			if (s) obs_source_video_render(s); else obs_render_main_texture_src_color_only();
			webcamBrute = false;
			gs_texrender_end(m->aTex);
		}
		gs_blend_state_pop();
		int a = m->aTour, b = 1 - a;
		gs_stage_texture(m->aStage[a], gs_texrender_get_texture(m->aTex));
		m->aPlein[a] = true;
		uint8_t *d;
		uint32_t pas;
		if (m->aPlein[b] && gs_stagesurface_map(m->aStage[b], &d, &pas)) { // image précédente : la carte ne nous attend jamais
			std::lock_guard g2(m->aVerrou);
			m->aImage.resize(nl * nh * 4);
			for (int y = 0; y < nh; y++) memcpy(m->aImage.data() + y * nl * 4, d + y * pas, nl * 4);
			for (size_t i = 3; i < m->aImage.size(); i += 4) m->aImage[i] = (char)255;
			m->aL = nl, m->aH = nh;
			gs_stagesurface_unmap(m->aStage[b]);
		}
		m->aTour = b;
	}
	/* mire animée, pour les essais */
	struct Mire { float t = 0; };
	static void mireEnregistre()
	{
		static obs_source_info i = {};
		i.id = "nacre_mire";
		i.type = OBS_SOURCE_TYPE_INPUT;
		i.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
		i.get_name = [](void *) { return "Mire"; };
		i.create = [](obs_data_t *, obs_source_t *) -> void * { return new Mire; };
		i.destroy = [](void *p) { delete (Mire *)p; };
		i.get_width = [](void *) -> uint32_t { return 1920; };
		i.get_height = [](void *) -> uint32_t { return 1080; };
		i.video_tick = [](void *p, float s) { ((Mire *)p)->t += s; };
		i.video_render = [](void *p, gs_effect_t *) {
			float t = ((Mire *)p)->t;
			gs_effect_t *e = obs_get_base_effect(OBS_EFFECT_SOLID);
			auto c = gs_effect_get_param_by_name(e, "color");
			while (gs_effect_loop(e, "Solid")) {
				for (int k = 0; k < 9; k++) {
					vec4 v;
					vec4_set(&v, k ? .5f + .5f * sinf(k * 1.9f) : .09f, k ? .5f + .5f * sinf(k * 2.7f + 1) : .1f, k ? .5f + .5f * sinf(k * 3.3f + 2) : .2f, 1);
					gs_effect_set_vec4(c, &v);
					gs_matrix_push();
					if (k) gs_matrix_translate3f(fmodf(t * (90 + 40 * k) + k * 260, 1700), 90.f + k * 95, 0);
					gs_draw_sprite(nullptr, 0, k ? 220 : 1920, k ? 80 : 1080);
					gs_matrix_pop();
				}
			}
		};
		obs_register_source_s(&i, sizeof i);
	}
};
