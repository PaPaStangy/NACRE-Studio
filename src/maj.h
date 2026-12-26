// Mises à jour automatiques, depuis les versions publiées sur GitHub.
// Le fichier vient seulement du projet officiel, et son empreinte est vérifiée deux fois.
#pragma once
#include "comptes.h"
#ifndef NS_VERSION
#define NS_VERSION "0.0.0"
#endif

class Maj {
public:
	std::function<bool()> occupe;                 // direct ou enregistrement en cours : on ne touche à rien
	std::function<bool()> automatique;
	std::atomic<bool> fini{false}, cherche{false};

	json etat() { std::lock_guard l(v); return {{"version", NS_VERSION}, {"etat", e}, {"neuve", neuve}, {"notes", notes}, {"pct", pct}, {"texte", texte}}; }
	bool prete() { std::lock_guard l(v); return e == "prete"; }

	void demarre()
	{
		std::thread([this] {
			CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			dors(baseEssai().empty() ? 15000 : 500); // d'abord, laisser le logiciel démarrer
			ULONGLONG prochain = 0;
			while (!fini) {
				bool demande = cherche.exchange(false);
				if (demande || (automatique() && GetTickCount64() >= prochain)) {
					prochain = GetTickCount64() + 6 * 3600 * 1000ull;
					try { regarde(demande); }
					catch (const std::exception &x) { met("erreur", "La recherche n'a pas marché."); blog(LOG_WARNING, "[Nacre Studio] mise à jour : %s", x.what()); }
					if (repousse) prochain = GetTickCount64() + 60 * 1000ull, repousse = false;
				}
				dors(1000);
			}
		}).detach();
	}
	// À appeler tout à la fin, quand le moteur est arrêté.
	bool installe(bool relance)
	{
		fs::path f = fichier();
		if (!prete() || empreinte(f) != attendue) return false; // revérifié juste avant de s'en servir
		std::wstring c = L"\"" + f.wstring() + L"\" /S" + (relance ? L" /RELANCE" : L"");
		STARTUPINFOW s = {sizeof s};
		PROCESS_INFORMATION p;
		if (!CreateProcessW(f.c_str(), c.data(), nullptr, nullptr, FALSE, 0, nullptr, f.parent_path().c_str(), &s, &p)) return false;
		CloseHandle(p.hThread);
		CloseHandle(p.hProcess);
		return true;
	}
	static std::array<int, 3> chiffres(const std::string &s)
	{
		std::array<int, 3> r{-1, 0, 0};
		if (sscanf(s.c_str() + (!s.empty() && (s[0] == 'v' || s[0] == 'V')), "%d.%d.%d", &r[0], &r[1], &r[2]) < 1) r[0] = -1;
		return r;
	}

private:
	static constexpr const char *PROJET = "https://api.github.com/repos/PaPaStangy/NACRE-Studio/releases/latest";
	static constexpr const char *DEBUT = "https://github.com/PaPaStangy/NACRE-Studio/releases/download/";
	static constexpr const char *NOM = "Nacre-Studio-Installation.exe";
	std::mutex v;
	std::string e = "rien", neuve, notes, texte, attendue;
	int pct = 0;
	bool repousse = false;

	void dors(int ms) { for (; ms > 0 && !fini && !cherche; ms -= 100) Sleep(100); }
	void met(const char *x, const std::string &t = "") { std::lock_guard l(v); e = x, texte = t; }
	static fs::path fichier()
	{
		fs::path d = dossierWin(FOLDERID_LocalAppData) / L"Nacre Studio" / L"maj";
		std::error_code c;
		fs::create_directories(d, c);
		return d / L"Nacre-Studio-Installation.exe";
	}
	struct Sha { // SHA-256 de Windows
		HCRYPTPROV p = 0;
		HCRYPTHASH h = 0;
		Sha() { CryptAcquireContextW(&p, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT); CryptCreateHash(p, CALG_SHA_256, 0, 0, &h); }
		~Sha() { CryptDestroyHash(h); CryptReleaseContext(p, 0); }
		void plus(const void *d, size_t n) { CryptHashData(h, (const BYTE *)d, (DWORD)n, 0); }
		std::string fin() { BYTE b[32]; DWORD n = 32; std::string r; if (!CryptGetHashParam(h, HP_HASHVAL, b, &n, 0)) return ""; for (BYTE x : b) { char t[3]; sprintf(t, "%02x", x); r += t; } return r; }
	};
	static std::string empreinte(const fs::path &f)
	{
		std::ifstream i(f, std::ios::binary);
		if (!i) return "";
		Sha s;
		std::vector<char> t(1 << 16);
		while (i.read(t.data(), t.size()) || i.gcount()) s.plus(t.data(), (size_t)i.gcount());
		return s.fin();
	}
	void regarde(bool demande)
	{
		if (prete() && !demande) return;
		if (demande) met("cherche");
		Rep r = web("GET", PROJET, "Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n");
		if (r.code == 404) return met("ajour"); // aucune version publiée
		json j = r.j();
		if (r.code != 200 || !j.is_object()) return met("erreur", r.code ? "GitHub ne répond pas bien. Réessaie plus tard." : "Pas de connexion à GitHub.");
		std::string tag = j.value("tag_name", "");
		if (chiffres(tag) <= chiffres(NS_VERSION)) return met("ajour");
		std::string url, sha;
		double taille = 0;
		if (j.contains("assets") && j["assets"].is_array()) for (auto &a : j["assets"]) if (a.value("name", "") == NOM && a.contains("digest") && a["digest"].is_string()) url = a.value("browser_download_url", ""), sha = a["digest"], taille = a.value("size", 0.0);
		if (url.rfind(DEBUT, 0) || sha.rfind("sha256:", 0) || sha.size() != 71 || taille < 1e6 || taille > 4e8) return met("erreur", "La nouvelle version n'est pas complète sur GitHub.");
		sha = sha.substr(7);
		{ std::lock_guard l(v); neuve = tag[0] == 'v' ? tag.substr(1) : tag; notes = j.contains("body") && j["body"].is_string() ? j["body"].get<std::string>().substr(0, 6000) : ""; attendue = sha; pct = 0; }
		if (empreinte(fichier()) == sha) return met("prete"); // déjà téléchargée
		if (occupe()) { repousse = true; return met("attend"); }
		met("telecharge");
		telecharge(url, sha, taille);
	}
	void telecharge(const std::string &url, const std::string &sha, double taille)
	{
		fs::path f = fichier(), t = f;
		t += L".partiel";
		std::string h;
		{
			Lien l;
			std::ofstream o(t, std::ios::binary | std::ios::trunc);
			DWORD code = 0, n = sizeof code;
			if (!o || !l.ouvre("GET", adresse(url)) || !WinHttpSendRequest(l.q, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(l.q, nullptr) || !WinHttpQueryHeaders(l.q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr) || code != 200) return met("erreur", "Le téléchargement n'a pas démarré.");
			Sha s;
			std::vector<char> b(1 << 16);
			double lu = 0;
			while (!fini && WinHttpReadData(l.q, b.data(), (DWORD)b.size(), &n) && n) {
				if (occupe()) { repousse = true; return met("attend"); } // le direct passe avant
				o.write(b.data(), n);
				s.plus(b.data(), n);
				if ((lu += n) > taille) break;
				std::lock_guard g(v);
				pct = (int)(lu * 100 / taille);
			}
			o.close();
			if (fini) return;
			if (!o) return met("erreur", "Plus assez de place pour la mise à jour.");
			h = s.fin();
		}
		std::error_code c;
		if (h != sha) { fs::remove(t, c); return met("erreur", "Le fichier reçu n'est pas le bon. Je l'ai effacé."); }
		if (!MoveFileExW(t.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) return met("erreur", "Impossible de ranger la mise à jour.");
		met("prete");
	}
};
