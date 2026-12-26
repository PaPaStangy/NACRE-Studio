// Twitch et YouTube : connexion officielle (jamais de mot de passe ici), tchat, titre et événements.
#pragma once
#include "outils.h"
#include "alerte.h"
#include <winhttp.h>
#include <atomic>
#include <thread>
#include <deque>
#include <map>
#include <functional>

struct Rep { int code = 0; std::string corps; json j() const { return json::parse(corps, nullptr, false); } };

#ifdef NS_WINE
inline std::string &baseEssai() { static std::string b = getenv("NSTEST") && getenv("NSAPI") ? getenv("NSAPI") : ""; return b; }
#else
inline std::string &baseEssai() { static std::string b; return b; } // vraie version : toujours les vrais sites
#endif
// En essai seulement : les demandes vont vers un faux Twitch/YouTube local.
inline std::string adresse(const std::string &u)
{
	if (baseEssai().empty()) return u;
	size_t p = u.find("://");
	return (u[0] == 'w' ? "http://" : "http://") + baseEssai() + "/" + u.substr(p + 3);
}
inline std::string enc(const std::string &s)
{
	std::string r;
	char t[4];
	for (unsigned char c : s) if (isalnum(c) || strchr("-_.~", c)) r += c; else { sprintf(t, "%%%02X", c); r += t; }
	return r;
}
struct Lien { // ferme tout seul les poignées WinHTTP
	HINTERNET s = nullptr, c = nullptr, q = nullptr;
	~Lien() { if (q) WinHttpCloseHandle(q); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s); }
	bool ouvre(const std::string &methode, const std::string &url)
	{
		std::wstring u = large(url);
		URL_COMPONENTS x = {sizeof x};
		wchar_t h[256], p[4096];
		x.lpszHostName = h, x.dwHostNameLength = 256, x.lpszUrlPath = p, x.dwUrlPathLength = 4096;
		if (!WinHttpCrackUrl(u.c_str(), 0, 0, &x)) return false;
		s = WinHttpOpen(L"NacreStudio/1.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
		if (!s) return false;
		WinHttpSetTimeouts(s, 8000, 8000, 10000, 15000);
		c = WinHttpConnect(s, h, x.nPort, 0);
		q = c ? WinHttpOpenRequest(c, large(methode).c_str(), p, nullptr, nullptr, nullptr, x.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
		return q != nullptr;
	}
};
inline Rep web(const std::string &methode, const std::string &url, const std::string &entetes = "", const std::string &corps = "")
{
	Rep r;
	Lien l;
	if (!l.ouvre(methode, adresse(url))) return r;
	std::wstring e = large(entetes);
	if (!WinHttpSendRequest(l.q, e.empty() ? nullptr : e.c_str(), e.empty() ? 0 : (DWORD)-1, (void *)corps.data(), (DWORD)corps.size(), (DWORD)corps.size(), 0) || !WinHttpReceiveResponse(l.q, nullptr)) return r;
	DWORD code = 0, n = sizeof code;
	WinHttpQueryHeaders(l.q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr);
	char t[8192];
	while (WinHttpReadData(l.q, t, sizeof t, &n) && n && r.corps.size() < 8000000) r.corps.append(t, n);
	r.code = (int)code;
	return r;
}
struct Prise { // connexion permanente (WebSocket)
	Lien l;
	HINTERNET w = nullptr;
	~Prise() { if (w) WinHttpCloseHandle(w); }
	bool ouvre(std::string url)
	{
		url = adresse(url);
		if (url.rfind("wss://", 0) == 0) url = "https://" + url.substr(6);
		if (!l.ouvre("GET", url)) return false;
		WinHttpSetTimeouts(l.q, 8000, 8000, 10000, 600000); // Twitch envoie un signe toutes les 5 minutes
		if (!WinHttpSetOption(l.q, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0) || !WinHttpSendRequest(l.q, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(l.q, nullptr)) return false;
		w = WinHttpWebSocketCompleteUpgrade(l.q, 0);
		return w != nullptr;
	}
	bool dit(const std::string &s) { return WinHttpWebSocketSend(w, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, (void *)s.data(), (DWORD)s.size()) == 0; }
	bool lit(std::string &out)
	{
		out.clear();
		char t[16384];
		for (;;) {
			DWORD n = 0;
			WINHTTP_WEB_SOCKET_BUFFER_TYPE k;
			if (WinHttpWebSocketReceive(w, t, sizeof t, &n, &k) != 0 || k == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) return false;
			out.append(t, n);
			if (k == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE || k == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) return true;
			if (out.size() > 4000000) return false;
		}
	}
	void coupe() { if (w) WinHttpWebSocketClose(w, 1000, nullptr, 0); }
};
inline std::string sha256url(const std::string &s)
{
	HCRYPTPROV p;
	HCRYPTHASH h;
	BYTE d[32];
	DWORD n = 32;
	CryptAcquireContextW(&p, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT);
	CryptCreateHash(p, CALG_SHA_256, 0, 0, &h);
	CryptHashData(h, (const BYTE *)s.data(), (DWORD)s.size(), 0);
	CryptGetHashParam(h, HP_HASHVAL, d, &n, 0);
	CryptDestroyHash(h);
	CryptReleaseContext(p, 0);
	static const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	std::string r;
	for (int i = 0; i < 32; i += 3) {
		int x = d[i] << 16 | (i + 1 < 32 ? d[i + 1] << 8 : 0) | (i + 2 < 32 ? d[i + 2] : 0);
		r += a[x >> 18 & 63]; r += a[x >> 12 & 63];
		if (i + 1 < 32) r += a[x >> 6 & 63];
		if (i + 2 < 32) r += a[x & 63];
	}
	return r;
}

#define YT "https://www.googleapis.com/youtube/v3/"
class Comptes {
public:
	// Branchements fournis par le moteur
	std::function<std::string(const std::string &)> secret;             // lit un secret chiffré
	std::function<void(const std::string &, const std::string &)> garde; // l'enregistre chiffré
	std::function<json()> reglages;
	std::function<bool()> enDirect;
	int port = 0;
	std::atomic<bool> fini{false};

	json etat()
	{
		std::lock_guard l(v);
		json j = {{"tw", c[0].json_()}, {"yt", c[1].json_()}, {"dernier", numero}, {"lecture", lectureTw}};
		if (!baseEssai().empty()) j["google"] = adresseGoogle;
		return j;
	}
	json messages(long long depuis)
	{
		std::lock_guard l(v);
		json a = json::array();
		for (auto &m : fil) if (m["n"].get<long long>() > depuis) a.push_back(m);
		return a;
	}
	void demarre()
	{
		// Une réponse inattendue d'un site ne doit jamais arrêter le logiciel : on note, on attend, on reprend.
		auto fil = [this](const char *nom, void (Comptes::*f)()) {
			std::thread([this, nom, f] {
				CoInitializeEx(nullptr, COINIT_MULTITHREADED);
				while (!fini) {
					try { (this->*f)(); return; } catch (const std::exception &e) { blog(LOG_WARNING, "[Nacre Studio] %s : %s", nom, e.what()); dors(5000); }
				}
			}).detach();
		};
		fil("comptes", &Comptes::reprend);
		fil("tchat Twitch", &Comptes::ircBoucle);
		fil("suivis Twitch", &Comptes::evenementsBoucle);
		fil("YouTube", &Comptes::ytBoucle);
	}

	/* ---------- connexion ---------- */
	std::string relie(const std::string &pf)
	{
		std::string id = reglages()["comptes"][pf]["id"];
		if (id.empty()) return "Colle d'abord l'identifiant de ton application.";
		if (pf == "tw") {
			Rep r = web("POST", "https://id.twitch.tv/oauth2/device", FORM, "client_id=" + enc(id) + "&scopes=" + enc(DROITS_TW));
			json j = r.j();
			if (r.code != 200 || !j.is_object() || !j.contains("device_code")) return r.code ? "Twitch refuse cet identifiant. Vérifie que l'application est de type « Public »." : "Twitch ne répond pas. Vérifie ta connexion.";
			std::string u = j["verification_uri"], dc = j["device_code"];
			{ std::lock_guard l(v); c[0].etape = "attente"; c[0].code = j.value("user_code", ""); c[0].erreur = ""; }
			int tour = ++essai[0];
			ouvre(u);
			std::thread([this, id, dc, tour, pas = j.value("interval", 5), fin = GetTickCount64() + j.value("expires_in", 1800) * 1000ull] {
				try { while (!fini && essai[0] == tour && GetTickCount64() < fin) {
					dors(pas * 1000);
					Rep r = web("POST", "https://id.twitch.tv/oauth2/token", FORM, "client_id=" + enc(id) + "&scopes=" + enc(DROITS_TW) + "&device_code=" + enc(dc) + "&grant_type=" + enc("urn:ietf:params:oauth:grant-type:device_code"));
					if (essai[0] != tour) return;
					if (r.code == 200) { prends(0, r.j()); identite(0); return; }
					if (r.code && r.corps.find("authorization_pending") == std::string::npos) return rate(0, "Twitch a refusé la connexion. Recommence.");
				}
				if (essai[0] == tour) rate(0, "Le temps est passé. Recommence."); } catch (const std::exception &) { rate(0, "Twitch a répondu quelque chose d'inattendu. Recommence."); }
			}).detach();
			return "";
		}
		verif = hasard(40), jetonEtat = hasard(16);
		{ std::lock_guard l(v); c[1].etape = "attente"; c[1].erreur = ""; }
		ouvre("https://accounts.google.com/o/oauth2/v2/auth?client_id=" + enc(id) + "&redirect_uri=" + enc(retour()) + "&response_type=code&scope=" + enc("https://www.googleapis.com/auth/youtube") + "&code_challenge=" + sha256url(verif) + "&code_challenge_method=S256&state=" + jetonEtat + "&access_type=offline&prompt=consent");
		return "";
	}
	std::string adresseGoogle; // dernière page ouverte, pour les essais
	// Retour de la page de Google vers ce PC
	bool retourGoogle(const std::string &code, const std::string &etat)
	{
		if (jetonEtat.empty() || etat != jetonEtat) return false;
		jetonEtat.clear();
		std::string id = reglages()["comptes"]["yt"]["id"], sec = secret("yt-secret");
		Rep r = code.empty() ? Rep{} : web("POST", "https://oauth2.googleapis.com/token", FORM, "client_id=" + enc(id) + (sec.empty() ? "" : "&client_secret=" + enc(sec)) + "&code=" + enc(code) + "&code_verifier=" + verif + "&grant_type=authorization_code&redirect_uri=" + enc(retour()));
		if (r.code != 200) return rate(1, "YouTube a refusé la connexion. Vérifie l'identifiant et le code secret."), false;
		prends(1, r.j());
		identite(1);
		return true;
	}
	void delie(const std::string &pf)
	{
		int i = pf == "yt";
		++essai[i];
		if (i == 0) { std::string a = acces(0); if (!a.empty()) web("POST", "https://id.twitch.tv/oauth2/revoke", FORM, "client_id=" + enc(reglages()["comptes"]["tw"]["id"]) + "&token=" + enc(a)); }
		else if (std::string a = lisJeton(1).value("r", ""); !a.empty()) web("POST", "https://oauth2.googleapis.com/revoke", FORM, "token=" + enc(a));
		garde(JETON[i], "");
		std::lock_guard l(v);
		c[i] = Compte{};
	}

	/* ---------- titre commun ---------- */
	json titre(const std::string &t, bool tw, bool yt)
	{
		json r = json::object();
		if (tw) {
			auto x = compte(0);
			if (!x.relie) r["tw"] = "Relie ton compte Twitch.";
			else r["tw"] = api(0, "PATCH", "https://api.twitch.tv/helix/channels?broadcaster_id=" + x.id, json{{"title", couper(t, 140)}}).code == 204 ? "" : "Twitch n'a pas pris le titre.";
		}
		if (yt) {
			if (!compte(1).relie) r["yt"] = "Relie ton compte YouTube.";
			else {
				json b = diffusion();
				if (b.is_null()) r["yt"] = "attente", titreEnAttente(t);
				else { titreEnAttente(""); r["yt"] = titreYt(b, t) ? "" : "YouTube n'a pas pris le titre."; }
			}
		}
		return r;
	}
	/* ---------- écrire dans le tchat ---------- */
	json ecris(const std::string &t, bool tw, bool yt)
	{
		json r = json::object(), vers = json::array();
		{ std::lock_guard l(v); envois.push_back(t); if (envois.size() > 10) envois.pop_front(); }
		if (tw) {
			auto x = compte(0);
			Rep a = x.relie ? api(0, "POST", "https://api.twitch.tv/helix/chat/messages", json{{"broadcaster_id", x.id}, {"sender_id", x.id}, {"message", couper(t, 480)}}) : Rep{};
			json d = a.j();
			bool ok = a.code == 200 && d.contains("data") && !d["data"].empty() && d["data"][0].value("is_sent", false);
			if (ok) vers.push_back("tw"); else r["tw"] = "Twitch n'a pas pris le message.";
		}
		if (yt) {
			std::string k;
			{ std::lock_guard l(v); k = tchatYt; }
			Rep a = k.empty() ? Rep{} : api(1, "POST", YT "liveChat/messages?part=snippet", json{{"snippet", {{"liveChatId", k}, {"type", "textMessageEvent"}, {"textMessageDetails", {{"messageText", couper(t, 195)}}}}}});
			if (a.code == 200) vers.push_back("yt"); else r["yt"] = k.empty() ? "Le tchat YouTube s'ouvre avec le direct." : "YouTube n'a pas pris le message.";
		}
		if (!vers.empty()) message(vers.size() > 1 ? "" : vers[0].get<std::string>(), "Toi", t, "moi", vers);
		return r;
	}
	// Clé de stream fournie par Twitch : plus besoin de la copier.
	std::string cleTwitch()
	{
		auto x = compte(0);
		if (!x.relie) return "";
		json j = api(0, "GET", "https://api.twitch.tv/helix/streams/key?broadcaster_id=" + x.id).j();
		return j.is_object() && j.contains("data") && !j["data"].empty() ? j["data"][0].value("stream_key", "") : "";
	}
	// Une alerte, si ce type est allumé dans les réglages
	void alerte(const std::string &genre, const std::string &pf, const std::string &t, const std::string &d, bool force = false)
	{
		json r = reglages()["alertes"];
		if (!force) message(pf, "", t + (d.empty() ? "" : " : " + d), "evt");
		if (!force && (!r["on"].get<bool>() || !r.value(genre, true))) return;
		Alertes::unique().ajoute({t, d, pf == "yt" ? 0xe0393eu : pf == "tw" ? 0x7a5cffu : 0x8b6cffu, r["duree"].get<float>(), r["son"].get<bool>()});
	}

private:
	static constexpr const char *FORM = "Content-Type: application/x-www-form-urlencoded\r\n";
	static constexpr const char *DROITS_TW = "user:write:chat channel:manage:broadcast moderator:read:followers channel:read:stream_key";
	static constexpr const char *JETON[2] = {"jeton-tw", "jeton-yt"};
	struct Compte {
		bool relie = false;
		std::string id, nom, login, etape, code, erreur;
		json json_() const { return {{"relie", relie}, {"nom", nom}, {"etape", etape}, {"code", code}, {"erreur", erreur}}; }
	};
	std::mutex v, vj[2];
	Compte c[2];
	std::atomic<int> essai[2]{};
	std::string verif, jetonEtat, tchatYt, attente;
	std::deque<json> fil;
	long long numero = 0;
	bool lectureTw = false;

	Compte compte(int i) { std::lock_guard l(v); return c[i]; }
	std::string retour() { return "http://127.0.0.1:" + std::to_string(port) + "/oauth"; }
	void dors(int ms) { for (; ms > 0 && !fini; ms -= 100) Sleep(100); }
	static std::string couper(const std::string &s, size_t n) // sans casser un accent
	{
		size_t i = 0, k = 0;
		while (i < s.size() && k < n) { unsigned char x = s[i]; i += x < 0x80 ? 1 : x < 0xE0 ? 2 : x < 0xF0 ? 3 : 4; k++; }
		return s.substr(0, i);
	}
	void ouvre(const std::string &u)
	{
		adresseGoogle = u;
		if (u.rfind("https://", 0) == 0 && baseEssai().empty()) ShellExecuteW(nullptr, L"open", large(u).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}
	void rate(int i, const std::string &e) { std::lock_guard l(v); c[i].etape = ""; c[i].code = ""; c[i].erreur = e; }
	json lisJeton(int i) { json j = json::parse(secret(JETON[i]), nullptr, false); return j.is_object() ? j : json::object(); }
	void prends(int i, const json &j)
	{
		json a = lisJeton(i);
		a["a"] = j.value("access_token", "");
		if (j.contains("refresh_token")) a["r"] = j["refresh_token"];
		a["x"] = (long long)time(nullptr) + j.value("expires_in", 3600) - 120;
		garde(JETON[i], a.dump());
	}
	std::string acces(int i, bool neuf = false)
	{
		std::lock_guard l(vj[i]);
		json j = lisJeton(i);
		if (!j.contains("a")) return "";
		if (!neuf && j.value("x", 0ll) > (long long)time(nullptr)) return j["a"];
		std::string id = reglages()["comptes"][i ? "yt" : "tw"]["id"], sec = i ? secret("yt-secret") : "";
		Rep r = web("POST", i ? "https://oauth2.googleapis.com/token" : "https://id.twitch.tv/oauth2/token", FORM, "client_id=" + enc(id) + (sec.empty() ? "" : "&client_secret=" + enc(sec)) + "&grant_type=refresh_token&refresh_token=" + enc(j.value("r", "")));
		if (r.code == 200) { prends(i, r.j()); return lisJeton(i)["a"]; }
		if (r.code == 400 || r.code == 401) { garde(JETON[i], ""); std::lock_guard l2(v); c[i] = Compte{}; c[i].erreur = "La connexion a expiré. Relie ton compte à nouveau."; }
		return "";
	}
	Rep api(int i, const std::string &m, const std::string &u, const json &corps = nullptr)
	{
		for (int k = 0; k < 2; k++) {
			std::string a = acces(i, k == 1);
			if (a.empty()) return {};
			std::string h = "Authorization: Bearer " + a + "\r\n" + (i ? "" : "Client-Id: " + reglages()["comptes"]["tw"]["id"].get<std::string>() + "\r\n") + (corps.is_null() ? "" : "Content-Type: application/json; charset=utf-8\r\n");
			Rep r = web(m, u, h, corps.is_null() ? "" : corps.dump(-1, ' ', false, json::error_handler_t::replace));
			if (r.code != 401) return r;
		}
		return {401, ""};
	}
	void identite(int i)
	{
		Compte n;
		if (i == 0) {
			json j = api(0, "GET", "https://api.twitch.tv/helix/users").j();
			if (j.is_object() && j.contains("data") && !j["data"].empty()) { auto &d = j["data"][0]; n.id = d.value("id", ""); n.login = d.value("login", ""); n.nom = d.value("display_name", n.login); }
		} else {
			json j = api(1, "GET", YT "channels?part=snippet&mine=true").j();
			if (j.is_object() && j.contains("items") && !j["items"].empty()) { n.id = j["items"][0].value("id", ""); n.nom = j["items"][0]["snippet"].value("title", "Ma chaîne"); }
		}
		n.relie = !n.id.empty();
		if (!n.relie) return rate(i, i ? "Aucune chaîne YouTube sur ce compte." : "Twitch n'a pas donné ton nom.");
		std::lock_guard l(v);
		c[i] = n;
	}
	void reprend()
	{
		for (int i = 0; i < 2; i++) for (int k = 0; k < 3 && !fini && lisJeton(i).contains("a"); k++) { identite(i); if (compte(i).relie) { std::lock_guard l(v); break; } dors(5000); }
	}
	void message(const std::string &pf, const std::string &qui, const std::string &t, const std::string &genre, const json &vers = nullptr)
	{
		std::lock_guard l(v);
		json m = {{"n", ++numero}, {"pf", pf}, {"qui", qui}, {"t", t}, {"g", genre}};
		if (!vers.is_null()) m["vers"] = vers;
		fil.push_back(m);
		if (fil.size() > 300) fil.pop_front();
	}

	/* ---------- tchat Twitch : la lecture marche avec le seul nom de la chaîne ---------- */
	std::string chaine()
	{
		auto x = compte(0);
		std::string s = x.relie ? x.login : reglages()["comptes"]["tw"]["chaine"].get<std::string>(), r;
		if (size_t p = s.rfind('/'); p != std::string::npos) s = s.substr(p + 1);
		for (char k : s) if (isalnum((unsigned char)k) || k == '_') r += (char)tolower(k);
		return r;
	}
	static std::map<std::string, std::string> etiquettes(const std::string &s)
	{
		std::map<std::string, std::string> r;
		size_t i = 0;
		while (i < s.size()) {
			size_t f = s.find(';', i), e = s.find('=', i);
			if (f == std::string::npos) f = s.size();
			if (e < f) {
				std::string b;
				for (size_t k = e + 1; k < f; k++) if (s[k] == '\\' && k + 1 < f) { char x = s[++k]; b += x == 's' ? ' ' : x == ':' ? ';' : x == 'n' || x == 'r' ? ' ' : x; } else b += s[k];
				r[s.substr(i, e - i)] = b;
			}
			i = f + 1;
		}
		return r;
	}
	void ligneIrc(Prise &p, std::string s)
	{
		std::map<std::string, std::string> e;
		if (s.rfind("PING", 0) == 0) { p.dit("PONG" + s.substr(4)); return; }
		if (s[0] == '@') { size_t x = s.find(' '); if (x == std::string::npos) return; e = etiquettes(s.substr(1, x - 1)); s.erase(0, x + 1); }
		size_t a = s.find(' ');
		if (s[0] != ':' || a == std::string::npos) return;
		size_t b = s.find(' ', a + 1), t = s.find(" :", a);
		std::string cmd = s.substr(a + 1, b - a - 1), txt = t == std::string::npos ? "" : s.substr(t + 2), qui = e["display-name"].empty() ? s.substr(1, s.find('!') - 1) : e["display-name"];
		if (cmd == "366" || cmd == "ROOMSTATE") { std::lock_guard l(v); lectureTw = true; }
		if (cmd == "PRIVMSG") {
			if (txt.rfind("\x01" "ACTION ", 0) == 0) txt = txt.substr(8, txt.size() - 9);
			auto x = compte(0);
			if (x.relie && e["user-id"] == x.id && e.count("client-nonce") == 0 && dejaDit(txt)) return;
			message("tw", qui, txt, "msg");
			if (int n = atoi(e["bits"].c_str())) alerte("don", "tw", qui + " offre " + std::to_string(n) + " bits", nettoieBits(txt));
		} else if (cmd == "USERNOTICE") {
			std::string g = e["msg-id"], mois = e["msg-param-cumulative-months"];
			if (g == "sub") alerte("abo", "tw", qui + " s'abonne !", txt);
			else if (g == "resub") alerte("abo", "tw", qui + " se réabonne", txt.empty() ? mois + " mois de soutien" : txt);
			else if (g == "submysterygift") { cadeaux = GetTickCount64(); alerte("abo", "tw", qui + " offre " + e["msg-param-mass-gift-count"] + " abonnements", "Merci !"); }
			else if (g == "subgift") { if (GetTickCount64() - cadeaux > 15000) alerte("abo", "tw", qui + " offre un abonnement", "à " + e["msg-param-recipient-display-name"]); }
			else if (g == "raid") alerte("raid", "tw", "Raid de " + (e["msg-param-displayName"].empty() ? qui : e["msg-param-displayName"]), e["msg-param-viewerCount"] + " personnes arrivent");
		}
	}
	ULONGLONG cadeaux = 0;
	std::deque<std::string> envois; // ce que Nacre Studio vient d'écrire : on ne le montre pas deux fois
	bool dejaDit(const std::string &t)
	{
		std::lock_guard l(v);
		auto i = std::find(envois.begin(), envois.end(), t);
		if (i == envois.end()) return false;
		return true;
	}
	static std::string nettoieBits(const std::string &t)
	{
		std::string r, m;
		for (char k : t + " ") if (k == ' ') { if (m.size() < 3 || !isdigit((unsigned char)m.back()) || !isalpha((unsigned char)m[0])) r += m + " "; m.clear(); } else m += k;
		while (!r.empty() && r.back() == ' ') r.pop_back();
		return r;
	}
	void ircBoucle()
	{
		int pause = 2000;
		while (!fini) {
			std::string ch = chaine();
			if (ch.empty()) { { std::lock_guard l(v); lectureTw = false; } dors(1000); continue; }
			{
				Prise p;
				if (p.ouvre("wss://irc-ws.chat.twitch.tv/") && p.dit("CAP REQ :twitch.tv/tags twitch.tv/commands") && p.dit("NICK justinfan" + std::to_string(10000 + GetTickCount64() % 80000)) && p.dit("JOIN #" + ch)) {
					pause = 2000;
					std::atomic<bool> stop{false};
					std::thread garde([&] { while (!stop && !fini && chaine() == ch) Sleep(300); if (!stop) p.coupe(); }); // changement de chaîne
					std::string m;
					while (!fini && p.lit(m)) {
						size_t i = 0;
						while (i < m.size()) { size_t f = m.find("\r\n", i); if (f == std::string::npos) f = m.size(); if (f > i) ligneIrc(p, m.substr(i, f - i)); i = f + 2; }
						if (chaine() != ch) break;
					}
					stop = true;
					garde.join();
				}
			}
			{ std::lock_guard l(v); lectureTw = false; }
			dors(pause);
			pause = std::min(60000, pause * 2);
		}
	}
	/* ---------- nouveaux suivis Twitch (compte relié) ---------- */
	void evenementsBoucle()
	{
		std::string url = "wss://eventsub.wss.twitch.tv/ws";
		while (!fini) {
			auto x = compte(0);
			if (!x.relie) { dors(1500); continue; }
			Prise p;
			std::string m, suite;
			if (p.ouvre(url)) while (!fini && p.lit(m)) {
				json j = json::parse(m, nullptr, false);
				if (!j.is_object()) continue;
				std::string t = j["metadata"].value("message_type", "");
				if (t == "session_welcome" && url.find("reconnect") == std::string::npos)
					api(0, "POST", "https://api.twitch.tv/helix/eventsub/subscriptions", json{{"type", "channel.follow"}, {"version", "2"}, {"condition", {{"broadcaster_user_id", x.id}, {"moderator_user_id", x.id}}}, {"transport", {{"method", "websocket"}, {"session_id", j["payload"]["session"].value("id", "")}}}});
				else if (t == "session_reconnect") { suite = j["payload"]["session"].value("reconnect_url", ""); break; }
				else if (t == "notification" && j["payload"]["subscription"].value("type", "") == "channel.follow") alerte("suivi", "tw", j["payload"]["event"].value("user_name", "Quelqu'un") + " te suit", "Bienvenue !");
				if (!compte(0).relie) break;
			}
			// Une adresse de reprise n'est acceptée que si elle est bien chez Twitch.
			url = suite.rfind("wss://eventsub.wss.twitch.tv/", 0) == 0 ? suite : "wss://eventsub.wss.twitch.tv/ws";
			if (suite.empty()) dors(8000);
		}
	}
	/* ---------- YouTube ---------- */
	void titreEnAttente(const std::string &t) { std::lock_guard l(v); attente = t; }
	json diffusion() // le direct en cours, sinon le prochain
	{
		json j = api(1, "GET", YT "liveBroadcasts?part=snippet,status&mine=true&broadcastType=all&maxResults=25").j(), r;
		if (!j.is_object() || !j.contains("items")) return nullptr;
		int mieux = 0;
		for (auto &b : j["items"]) {
			std::string s = b["status"].value("lifeCycleStatus", "");
			int n = s == "live" ? 4 : s == "liveStarting" || s == "testing" || s == "testStarting" ? 3 : s == "ready" ? 2 : s == "created" ? 1 : 0;
			if (n > mieux) mieux = n, r = b;
		}
		return r;
	}
	bool titreYt(json b, const std::string &t)
	{
		json s = {{"title", couper(t, 100)}};
		for (auto k : {"scheduledStartTime", "scheduledEndTime", "description"}) if (b["snippet"].contains(k)) s[k] = b["snippet"][k];
		if (!s.contains("scheduledStartTime")) s["scheduledStartTime"] = b["snippet"].value("actualStartTime", b["snippet"].value("publishedAt", ""));
		return api(1, "PUT", YT "liveBroadcasts?part=snippet", json{{"id", b["id"]}, {"snippet", s}}).code == 200;
	}
	void ytBoucle()
	{
		std::string page;
		bool premier = true;
		while (!fini) {
			if (!compte(1).relie || !enDirect()) { { std::lock_guard l(v); tchatYt.clear(); } page.clear(); premier = true; dors(1500); continue; }
			std::string k;
			{ std::lock_guard l(v); k = tchatYt; }
			if (k.empty()) {
				json b = diffusion();
				if (b.is_object() && b["status"].value("lifeCycleStatus", "") == "live") {
					k = b["snippet"].value("liveChatId", "");
					std::string t;
					{ std::lock_guard l(v); tchatYt = k; t = attente; attente.clear(); }
					if (!t.empty()) titreYt(b, t);
				}
				if (k.empty()) { dors(12000); continue; }
			}
			Rep r = api(1, "GET", YT "liveChat/messages?part=snippet,authorDetails&maxResults=200&liveChatId=" + enc(k) + (page.empty() ? "" : "&pageToken=" + enc(page)));
			json j = r.j();
			if (r.code != 200 || !j.is_object()) {
				if (r.code == 403 && r.corps.find("quota") != std::string::npos) { message("yt", "", "YouTube a atteint sa limite du jour : son tchat reprend demain.", "evt"); dors(3600000); }
				else { std::lock_guard l(v); tchatYt.clear(); page.clear(); }
				dors(12000);
				continue;
			}
			page = j.value("nextPageToken", "");
			for (auto &m : j["items"]) ytMessage(m, premier);
			premier = false;
			dors(std::max(baseEssai().empty() ? 8000 : 500, j.value("pollingIntervalMillis", 8000))); // 8 s : tient environ 4 h par jour dans la limite gratuite
		}
	}
	void ytMessage(json m, bool ancien)
	{
		json s = m.value("snippet", json::object());
		std::string t = s.value("type", ""), qui = m.contains("authorDetails") ? m["authorDetails"].value("displayName", "") : "", d = s.value("displayMessage", "");
		if (t == "textMessageEvent") { if (!(m.contains("authorDetails") && m["authorDetails"].value("isChatOwner", false) && dejaDit(d))) message("yt", qui, d, "msg"); return; }
		if (ancien) return;
		if (t == "superChatEvent") alerte("don", "yt", qui + " donne " + s["superChatDetails"].value("amountDisplayString", ""), s["superChatDetails"].value("userComment", ""));
		else if (t == "superStickerEvent") alerte("don", "yt", qui + " donne " + s["superStickerDetails"].value("amountDisplayString", ""), "");
		else if (t == "newSponsorEvent") alerte("abo", "yt", qui + " devient membre", "Bienvenue !");
		else if (t == "memberMilestoneChatEvent") alerte("abo", "yt", qui + " est toujours membre", s["memberMilestoneChatDetails"].value("userComment", ""));
		else if (t == "membershipGiftingEvent") alerte("abo", "yt", qui + " offre " + std::to_string(s["membershipGiftingDetails"].value("giftMembershipsCount", 1)) + " adhésions", "Merci !");
	}
#undef YT
};
