// Nacre Studio, logiciel de direct et d'enregistrement. Licence GPL v2 ou ultérieure.
// Le moteur vidéo est celui d'OBS Studio 33 (libobs). La fenêtre est une page locale, comme dans Nacre.
#include <map>
#include "http.h"
#include "moteur.h"
#include <winhttp.h>
#include "maj.h"
#ifdef NS_WINE
#include <initializer_list>
#include "winetest.h"
#endif

static Moteur *M;
static Comptes *K;
static Maj *U;
static std::atomic<bool> installeMaj{false};
static Serveur srv;
static std::string jeton;
static std::atomic<ULONGLONG> dernierSigne{GetTickCount64()}, demandeFermer{0};
static std::atomic<bool> quitte{false}, forcerFin{false}, montrer{false};
static HANDLE hEdge = nullptr;
static const wchar_t *TITRE = L"Nacre Studio";

/* ---------- journal (jamais de clé dedans) ---------- */
static FILE *journalF;
static std::mutex journalV;
static void journal(int niv, const char *f, va_list a, void *)
{
	if (niv > LOG_INFO) return;
	std::lock_guard l(journalV);
	if (!journalF) return;
	char t[16];
	time_t n = time(nullptr);
	strftime(t, sizeof t, "%H:%M:%S ", localtime(&n));
	fputs(t, journalF);
	vfprintf(journalF, f, a);
	fputc('\n', journalF);
	fflush(journalF);
}

/* ---------- fenêtre ---------- */
static BOOL CALLBACK cherche(HWND h, LPARAM p)
{
	wchar_t t[128], c[64];
	GetWindowTextW(h, t, 128);
	GetClassNameW(h, c, 64);
	if (IsWindowVisible(h) && !wcsncmp(t, TITRE, wcslen(TITRE)) && wcsstr(c, L"Chrome_WidgetWin")) { *(HWND *)p = h; return FALSE; }
	return TRUE;
}
static HWND fenetre() { HWND h = nullptr; EnumWindows(cherche, (LPARAM)&h); return h; }
static void ouvreFenetre()
{
	if (HWND h = fenetre()) { if (IsIconic(h)) ShowWindow(h, SW_RESTORE); SetForegroundWindow(h); return; }
	dernierSigne = GetTickCount64();
	demandeFermer = 0;
	std::wstring url = L"http://127.0.0.1:" + std::to_wstring(srv.port) + L"/";
	fs::path profil = dossierWin(FOLDERID_LocalAppData) / L"Nacre Studio" / L"fenetre";
	for (auto id : {FOLDERID_ProgramFilesX86, FOLDERID_ProgramFiles, FOLDERID_LocalAppData}) {
		fs::path e = dossierWin(id) / L"Microsoft/Edge/Application/msedge.exe";
		std::error_code ec;
		if (!fs::exists(e, ec)) continue;
		std::wstring c = L"\"" + e.wstring() + L"\" --app=" + url + L" --user-data-dir=\"" + profil.wstring() +
			L"\" --window-size=1360,880 --no-first-run --no-default-browser-check --disable-extensions --disable-sync --disable-background-mode --disable-background-networking --disable-component-update";
		STARTUPINFOW s = {sizeof s};
		PROCESS_INFORMATION p;
		if (CreateProcessW(nullptr, c.data(), nullptr, nullptr, FALSE, BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &s, &p)) {
			CloseHandle(p.hThread);
			if (hEdge) CloseHandle(hEdge);
			hEdge = p.hProcess;
			return;
		}
	}
	ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
static void choisitDossier()
{
	std::thread([] {
		CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		IFileOpenDialog *d = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
			DWORD o;
			d->GetOptions(&o);
			d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
			d->SetTitle(L"Où ranger tes vidéos ?");
			IShellItem *i = nullptr;
			PWSTR p = nullptr;
			if (SUCCEEDED(d->Show(fenetre())) && SUCCEEDED(d->GetResult(&i)) && SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
				M->regle({{"video", {{"dossier", u8(p)}}}});
				CoTaskMemFree(p);
			}
			if (i) i->Release();
			d->Release();
		}
		CoUninitialize();
	}).detach();
}

/* ---------- lien avec Nacre : on lit seulement si le micro est coupé ---------- */
static std::string demande(const wchar_t *chemin, int port)
{
	std::string r;
	HINTERNET s = WinHttpOpen(L"NacreStudio", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
	WinHttpSetTimeouts(s, 500, 500, 800, 1500);
	HINTERNET c = s ? WinHttpConnect(s, L"127.0.0.1", (INTERNET_PORT)port, 0) : nullptr, q = c ? WinHttpOpenRequest(c, L"GET", chemin, nullptr, nullptr, nullptr, 0) : nullptr;
	if (q && WinHttpSendRequest(q, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(q, nullptr)) {
		char t[8192];
		DWORD n;
		while (WinHttpReadData(q, t, sizeof t, &n) && n && r.size() < 8000000) r.append(t, n);
	}
	if (q) WinHttpCloseHandle(q);
	if (c) WinHttpCloseHandle(c);
	if (s) WinHttpCloseHandle(s);
	return r;
}
static void suitNacre()
{
	int port = getenv("NSNACRE") ? atoi(getenv("NSNACRE")) : 14564;
	while (!quitte) {
		int v = -1;
		json j = json::parse(demande(L"/api/get-devices", port), nullptr, false);
		if (j.is_object()) {
			// la réponse peut être enveloppée : { "Status": { "mixers": ... } }
			const json *m = j.contains("mixers") ? &j["mixers"] : nullptr;
			for (auto &[k, x] : j.items()) if (!m && x.is_object() && x.contains("mixers")) m = &x["mixers"];
			if (m && m->is_object() && !m->empty()) {
				v = 0;
				const json &g = m->begin().value();
				auto coupeFlux = [](const std::string &etat, const std::string &fn) { return etat == "MutedToAll" || (etat == "MutedToX" && (fn == "All" || fn == "ToStream")); };
				if (g.contains("cough_button")) { auto &c = g["cough_button"]; if (coupeFlux(c.value("state", ""), c.value("mute_type", ""))) v = 1; }
				if (g.contains("fader_status")) for (auto &[n, f] : g["fader_status"].items()) if (f.value("channel", "") == "Mic" && coupeFlux(f.value("mute_state", ""), f.value("mute_type", ""))) v = 1;
			}
		}
		M->nacre = v;
		for (int i = 0; i < (v < 0 ? 50 : 10) && !quitte; i++) Sleep(100);
	}
}

/* ---------- caméra virtuelle (celle d'OBS), pour TikTok LIVE Studio ---------- */
static std::atomic<bool> relance{false};
static const wchar_t *CLE_CAM = L"SOFTWARE\\Classes\\CLSID\\{A3FCE0F5-3493-419F-958A-ABA1250EC20B}\\InprocServer32";
static bool cameraInstallee()
{
	// Les deux versions (64 et 32 bits) doivent être là : le moteur regarde la seconde.
	for (DWORD vue : {RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY}) {
		wchar_t p[MAX_PATH] = L"";
		DWORD n = sizeof p;
		if (RegGetValueW(HKEY_LOCAL_MACHINE, CLE_CAM, nullptr, RRF_RT_REG_SZ | vue, nullptr, p, &n) != ERROR_SUCCESS || GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES) return false;
	}
	return true;
}
static std::string installeCamera()
{
	if (cameraInstallee()) return "";
	// Rangée hors du programme : une mise à jour ne la casse pas.
	fs::path src = fs::absolute(L"../../core/win-dshow/data"), d = dossierWin(FOLDERID_LocalAppData) / L"Nacre Studio" / L"camera";
	std::error_code e;
	fs::create_directories(d, e);
	for (auto f : {L"obs-virtualcam-module64.dll", L"obs-virtualcam-module32.dll", L"placeholder.png"}) fs::copy_file(src / f, d / f, fs::copy_options::overwrite_existing, e);
	std::wstring a = L"/c \"\"%windir%\\System32\\regsvr32.exe\" /i /s \"" + (d / L"obs-virtualcam-module64.dll").wstring() + L"\" & \"%windir%\\SysWOW64\\regsvr32.exe\" /i /s \"" + (d / L"obs-virtualcam-module32.dll").wstring() + L"\"\"";
	SHELLEXECUTEINFOW x = {sizeof x};
	x.fMask = SEE_MASK_NOCLOSEPROCESS;
	x.lpVerb = L"runas";
	x.lpFile = L"cmd.exe";
	x.lpParameters = a.c_str();
	x.nShow = SW_HIDE;
	if (!ShellExecuteExW(&x)) return "Windows a besoin de ton accord pour ajouter la caméra.";
	if (x.hProcess) { WaitForSingleObject(x.hProcess, 60000); CloseHandle(x.hProcess); }
	return cameraInstallee() ? "" : "La caméra n'a pas pu être ajoutée.";
}

/* ---------- demandes de la fenêtre ---------- */
static Reponse oui(const std::string &e = "")
{
	Reponse r;
	r.corps = json{{"erreur", e}}.dump();
	return r;
}
static Reponse traite(const Requete &q)
{
	Reponse r;
	std::string hote = "127.0.0.1:" + std::to_string(srv.port);
	auto h = q.entetes.find("host");
	auto en = [&](const char *k) { auto i = q.entetes.find(k); return i == q.entetes.end() ? std::string() : i->second; };
	if (h == q.entetes.end() || h->second != hote || (!en("origin").empty() && en("origin") != "http://" + hote)) return r.code = 403, r;
	std::string site = en("sec-fetch-site");
	std::string c = q.chemin.substr(0, q.chemin.find('?'));
	if (!site.empty() && site != "same-origin" && site != "none" && !(c == "/oauth" && q.methode == "GET")) return r.code = 403, r;
	if (c == "/") {
		r.type = "text/html; charset=utf-8";
		r.corps = ressource(1);
		size_t i = r.corps.find("%JETON%");
		if (i != std::string::npos) r.corps.replace(i, 7, jeton);
		r.plus = "Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data: blob:; font-src data:; connect-src 'self'\r\n";
		return r;
	}
	if (c == "/oauth") { // retour de la page de connexion de Google : protégé par un code à usage unique
		auto lis = [&](const std::string &k) {
			size_t i = q.chemin.find(k + "=");
			if (i == std::string::npos || (q.chemin[i - 1] != '?' && q.chemin[i - 1] != '&')) return std::string();
			std::string v, x = q.chemin.substr(i + k.size() + 1);
			for (size_t p = 0; p < x.size() && x[p] != '&'; p++) if (x[p] == '%' && p + 2 < x.size()) v += (char)strtol(x.substr(p + 1, 2).c_str(), nullptr, 16), p += 2; else v += x[p] == '+' ? ' ' : x[p];
			return v;
		};
		bool ok = K->retourGoogle(lis("code"), lis("state"));
		r.type = "text/html; charset=utf-8";
		r.corps = std::string("<!doctype html><meta charset=utf-8><title>Nacre Studio</title><body style=\"background:#17161c;color:#fff;font:20px Segoe UI,sans-serif;display:grid;place-content:center;height:90vh;text-align:center\">") + (ok ? "<h1>C'est relié</h1><p>Tu peux fermer cette page et revenir dans Nacre Studio.</p>" : "<h1>La connexion n'a pas marché</h1><p>Reviens dans Nacre Studio et recommence.</p>");
		return r;
	}
	if (c == "/favicon.ico") { r.type = "image/x-icon"; r.corps = ressource(2); return r; }
	if (c == "/api/ferme" && q.methode == "POST" && q.corps == jeton) { demandeFermer = GetTickCount64(); return oui(); }
	if (en("x-nacre") != jeton) return r.code = 403, r;
	dernierSigne = GetTickCount64();
	demandeFermer = 0;
	if (c == "/api/etat") {
		json e = M->etat();
		e["comptes"] = K->etat();
		e["camInstallee"] = cameraInstallee();
		e["maj"] = U->etat();
		r.corps = e.dump(-1, ' ', false, json::error_handler_t::replace);
		return r;
	}
	if (c == "/api/image") { r.type = "application/octet-stream"; size_t i = q.chemin.find("quoi=");
		int l = 0, h = 0;
		M->image(i == std::string::npos ? "" : q.chemin.substr(i + 5, 24), r.corps, l, h);
		r.plus = "X-L: " + std::to_string(l) + "\r\nX-H: " + std::to_string(h) + "\r\n";
		return r; }
	if (c == "/api/appareils") { r.corps = M->appareils().dump(-1, ' ', false, json::error_handler_t::replace); return r; }
	if (c == "/api/materiels") { r.corps = M->materiel().dump(); return r; }
	if (c == "/api/tailles") { r.corps = M->taillesCam().dump(); return r; }
	if (c == "/api/tchat") { r.corps = K->messages(atoll(q.chemin.substr(std::min(q.chemin.size(), c.size() + 8)).c_str())).dump(-1, ' ', false, json::error_handler_t::replace); return r; }
	if (q.methode != "POST") return r.code = 404, r;
	json j = q.corps.empty() ? json::object() : json::parse(q.corps);
	if (c == "/api/regle") return oui(M->regle(j));
	if (c == "/api/scene") { M->montre(j.at("id")); return oui(); }
	if (c == "/api/direct") {
		bool on = j.at("on");
		json R = M->reglages();
		if (on && R["live"]["tw"]["on"] && !M->aCle("tw")) if (auto k = K->cleTwitch(); !k.empty()) M->metCle("tw", k);
		auto e = M->direct(on);
		auto &T = R["titre"];
		if (on && (e.empty() || e[0] == '!') && !T["texte"].get<std::string>().empty()) std::thread([T, R] { CoInitializeEx(nullptr, COINIT_MULTITHREADED); try { auto E = K->etat(); K->titre(T["texte"], T["tw"].get<bool>() && E["tw"]["relie"].get<bool>() && R["live"]["tw"]["on"].get<bool>(), T["yt"].get<bool>() && E["yt"]["relie"].get<bool>() && R["live"]["yt"]["on"].get<bool>()); } catch (const std::exception &) {} }).detach();
		return oui(e);
	}
	if (c == "/api/titre") {
		M->regle({{"titre", {{"texte", j.at("texte")}, {"tw", j.at("tw")}, {"yt", j.at("yt")}, {"tk", j.at("tk")}}}});
		auto E = K->etat();
		r.corps = K->titre(j.at("texte"), j["tw"].get<bool>() && E["tw"]["relie"].get<bool>(), j["yt"].get<bool>() && E["yt"]["relie"].get<bool>()).dump();
		return r;
	}
	if (c == "/api/ecris") { r.corps = K->ecris(j.at("t"), j.at("tw"), j.at("yt")).dump(-1, ' ', false, json::error_handler_t::replace); return r; }
	if (c == "/api/compte") {
		std::string p = j.at("pf"), a = j.at("action");
		if (p != "tw" && p != "yt") return oui("Plateforme inconnue");
		if (a == "secret" && p == "yt") { M->garde("yt-secret", j.at("secret")); return oui(); }
		if (a == "delie") { K->delie(p); return oui(); }
		return oui(K->relie(p));
	}
	if (c == "/api/alerte") {
		std::string g = j.at("genre");
		if (g == "vide") { Alertes::unique().vide(); return oui(); }
		static const std::map<std::string, std::pair<const char *, const char *>> X = {{"suivi", {"Camille te suit", "Bienvenue !"}}, {"abo", {"Camille s'abonne !", "Hâte de voir la suite"}}, {"don", {"Camille offre 500 bits", "Merci pour le stream !"}}, {"raid", {"Raid de Camille", "42 personnes arrivent"}}};
		if (auto i = X.find(g); i != X.end()) K->alerte(g, "tw", i->second.first, i->second.second, true);
		return oui();
	}
	if (c == "/api/analyse") { std::string a = j.at("action"); return oui(a == "lance" ? M->lanceAnalyse() : a == "annule" ? M->annuleAnalyse() : M->gardeAnalyse()); }
	if (c == "/api/materiel") return oui(M->metMateriel(j.at("id"), j.at("v").get<double>(), j.at("auto")));
	if (c == "/api/pilote") return oui(M->reglagesPilote());
	if (c == "/api/camtk") return oui(M->cameraTk(j.at("on")));
	if (c == "/api/installecam") return oui(installeCamera());
	if (c == "/api/maj") {
		if (j.at("action") == "cherche") { U->cherche = true; return oui(); }
		{ std::lock_guard l(M->verrou); if (M->enDirect() || M->enregistre()) return oui("Arrête d'abord le direct et l'enregistrement."); }
		if (!U->prete()) return oui("La mise à jour n'est pas encore prête.");
		installeMaj = quitte = true;
		return oui();
	}
	if (c == "/api/relance") {
		{ std::lock_guard l(M->verrou); if (M->enDirect() || M->enregistre()) return oui("Arrête d'abord le direct et l'enregistrement."); }
		relance = quitte = true;
		return oui();
	}
	if (c == "/api/enregistre") return oui(M->enregistrement(j.at("on")));
	if (c == "/api/repere") return oui(M->repere());
	if (c == "/api/moment") return oui(M->moment());
	if (c == "/api/micro") { std::lock_guard l(M->verrou); M->microCoupe = j.at("coupe"); M->coupe(); return oui(); }
	if (c == "/api/cle") { std::string p = j.at("pf"); return p == "tw" || p == "yt" || p == "autre" || p == "tk" ? oui(M->metCle(p, j.at("cle"))) : oui("Plateforme inconnue"); }
	if (c == "/api/fichier") return oui(M->metFichier(j.at("id"), j.at("b64")));
	if (c == "/api/vu") { std::lock_guard l(M->verrou); M->derniere.clear(); M->alerte.clear(); return oui(); }
	if (c == "/api/test") { if (j.at("on")) return oui(M->lanceBanc(j.value("duree", 10))); M->bancStop = true; return oui(); }
	if (c == "/api/dossier") { choisitDossier(); return oui(); }
	if (c == "/api/ouvre") {
		static const std::map<std::string, const wchar_t *> liens = {{"tw", L"https://dashboard.twitch.tv/settings/stream"}, {"yt", L"https://www.youtube.com/live_dashboard"}, {"nacre", L"http://127.0.0.1:14564/"}, {"son", L"ms-settings:sound"}, {"apptw", L"https://dev.twitch.tv/console/apps/create"}, {"appyt", L"https://console.cloud.google.com/auth/clients"}, {"apiyt", L"https://console.cloud.google.com/apis/library/youtube.googleapis.com"}, {"ytaudience", L"https://console.cloud.google.com/auth/audience"}, {"projet", L"https://github.com/PaPaStangy/NACRE-Studio"}, {"nvfx", L"https://www.nvidia.com/en-us/geforce/broadcasting/broadcast-sdk/resources/"}, {"cam", L"ms-settings:privacy-webcam"}};
		std::string k = j.at("quoi");
		if (k == "videos") { std::error_code e; fs::path d = M->dossier(); fs::create_directories(d, e); ShellExecuteW(nullptr, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
		else if (k == "journal") ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + (donnees() / L"journal.txt").wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
		else if (auto i = liens.find(k); i != liens.end()) ShellExecuteW(nullptr, L"open", i->second, nullptr, nullptr, SW_SHOWNORMAL);
		return oui();
	}
	r.code = 404;
	return r;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	HANDLE mutex = CreateMutexW(nullptr, TRUE, L"NacreStudio-une-seule-fois"), signal = CreateEventW(nullptr, FALSE, FALSE, L"NacreStudio-montre");
	if (GetLastError() == ERROR_ALREADY_EXISTS && WaitForSingleObject(mutex, wcsstr(GetCommandLineW(), L"--relance") ? 20000 : 0) != WAIT_OBJECT_0) { SetEvent(signal); return 0; }
	wchar_t p[MAX_PATH];
	GetModuleFileNameW(nullptr, p, MAX_PATH);
	SetCurrentDirectoryW(fs::path(p).parent_path().c_str());
	std::error_code ec;
	fs::rename(donnees() / L"journal.txt", donnees() / L"journal-precedent.txt", ec);
	journalF = _wfopen((donnees() / L"journal.txt").c_str(), L"wb");
	base_set_log_handler(journal, nullptr);
	// Windows ne doit ni ralentir le moteur ni l'endormir quand un jeu est devant.
	SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
	PROCESS_POWER_THROTTLING_STATE th = {PROCESS_POWER_THROTTLING_CURRENT_VERSION, 0x5, 0};
	SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &th, sizeof th);
#ifdef NS_WINE
	ns_wine();
#endif
	M = new Moteur;
	K = new Comptes;
	K->secret = [](const std::string &k) { return M->secret(k); };
	K->garde = [](const std::string &k, const std::string &s) { M->garde(k, s); };
	K->reglages = [] { return M->reglages(); };
	K->enDirect = [] { return M->aLive.load(); };
	U = new Maj;
	U->occupe = [] { return M->aLive.load() || M->aVideo.load(); };
	U->automatique = [] { return M->reglages()["maj"]["auto"].get<bool>(); };
	jeton = getenv("NSJETON") && M->essai ? getenv("NSJETON") : hasard(24);
	srv.traite = traite;
	if (!srv.ouvre(14600)) { MessageBoxW(nullptr, L"Nacre Studio n'arrive pas à ouvrir sa fenêtre. Redémarre ton PC et réessaie.", TITRE, MB_ICONERROR); return 1; }
	if (!M->essai) ouvreFenetre(); // la fenêtre s'affiche pendant que le moteur démarre
	K->port = srv.port;
	M->demarre();
	K->demarre();
	U->demarre();
	std::thread(suitNacre).detach();

	// Touches qui marchent aussi pendant le jeu
	UINT mods = MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT;
	for (int i = 0; i < 4; i++) RegisterHotKey(nullptr, i + 1, mods, VK_F9 + i);
	SetTimer(nullptr, 0, 250, nullptr);
	MSG m;
	while (!quitte && GetMessageW(&m, nullptr, 0, 0) > 0) {
		if (m.message == WM_HOTKEY) {
			std::string e;
			if (m.wParam == 1) e = M->enregistrement(!M->enregistre());
			if (m.wParam == 2) e = M->repere();
			if (m.wParam == 3) e = M->moment();
			if (m.wParam == 4) { std::lock_guard l(M->verrou); M->microCoupe = !M->microCoupe; M->coupe(); }
			MessageBeep(e.empty() ? MB_OK : MB_ICONHAND);
		}
		if (m.message != WM_TIMER) { DispatchMessageW(&m); continue; }
		M->tourne();
		if (WaitForSingleObject(signal, 0) == WAIT_OBJECT_0) ouvreFenetre();
		if (M->essai) { if (GetFileAttributesW(L"stop.txt") != INVALID_FILE_ATTRIBUTES) quitte = true; continue; }
		if (montrer.exchange(false)) { ouvreFenetre(); continue; }
		if (forcerFin) { quitte = true; continue; }
		ULONGLONG t = GetTickCount64();
		bool fermee = (demandeFermer && t - demandeFermer > 3000) || t - dernierSigne > 180000 || (hEdge && WaitForSingleObject(hEdge, 0) == WAIT_OBJECT_0 && t - dernierSigne > 15000);
		if (!fermee || fenetre()) continue;
		bool actif;
		{ std::lock_guard l(M->verrou); actif = M->enDirect() || M->enregistre(); }
		if (actif) {
			// Le moteur continue pendant la question : rien n'est coupé.
			static std::atomic<bool> question{false};
			if (question.exchange(true)) continue;
			std::thread([] {
				int r = MessageBoxW(nullptr, L"Ton direct ou ton enregistrement continue.\n\nOui : tout arrêter et fermer.\nNon : rouvrir la fenêtre.", TITRE, MB_YESNO | MB_ICONQUESTION | MB_TOPMOST | MB_SETFOREGROUND);
				if (r == IDYES) forcerFin = true; else montrer = true;
				question = false;
			}).detach();
		} else quitte = true;
	}
	// Fin propre : on termine les fichiers avant de quitter.
	K->fini = U->fini = true;
	M->direct(false);
	M->cameraTk(false);
	M->enregistrement(false);
	for (int i = 0; i < 100; i++) { M->tourne(); bool vide; { std::lock_guard l(M->verrou); vide = M->sorties.empty(); } if (vide) break; Sleep(100); }
	M->arrete();
	if (journalF) fclose(journalF);
	// Mise à jour prête : on l'installe maintenant que tout est arrêté.
	bool auto_ = M->reglages()["maj"]["auto"];
	if ((installeMaj || (auto_ && !relance)) && U->prete()) { if (!U->installe(installeMaj) && installeMaj) relance = true; }
	if (relance) { STARTUPINFOW s = {sizeof s}; PROCESS_INFORMATION q; std::wstring l = L"\"" + std::wstring(p) + L"\" --relance"; CreateProcessW(nullptr, l.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &s, &q); }
	ReleaseMutex(mutex);
	TerminateProcess(GetCurrentProcess(), 0);
	return 0;
}
