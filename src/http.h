// Petit serveur local (127.0.0.1 uniquement) qui relie la fenêtre au moteur.
#pragma once
#include <winsock2.h>
#include <ws2tcpip.h>
#include <objbase.h>
#include <string>
#include <map>
#include <thread>
#include <functional>
#include <algorithm>

struct Requete { std::string methode, chemin, corps; std::map<std::string, std::string> entetes; };
struct Reponse { int code = 200; std::string type = "application/json; charset=utf-8", corps, plus; };

class Serveur {
	SOCKET s = INVALID_SOCKET;
public:
	int port = 0;
	std::function<Reponse(const Requete &)> traite;

	bool ouvre(int voulu)
	{
		WSADATA w;
		WSAStartup(MAKEWORD(2, 2), &w);
		for (int p = voulu; p < voulu + 20; p++) {
			s = socket(AF_INET, SOCK_STREAM, 0);
			BOOL seul = TRUE;
			setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (char *)&seul, sizeof seul);
			sockaddr_in a{};
			a.sin_family = AF_INET;
			a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			a.sin_port = htons((u_short)p);
			if (!bind(s, (sockaddr *)&a, sizeof a) && !listen(s, 16)) {
				port = p;
				std::thread([this] { for (;;) { SOCKET c = accept(s, nullptr, nullptr); if (c == INVALID_SOCKET) { Sleep(50); continue; } std::thread([this, c] { CoInitializeEx(nullptr, COINIT_MULTITHREADED); client(c); CoUninitialize(); }).detach(); } }).detach();
				return true;
			}
			closesocket(s);
		}
		return false;
	}

private:
	static bool envoie(SOCKET c, const char *d, size_t n)
	{
		while (n) { int k = send(c, d, (int)std::min<size_t>(n, 1 << 20), 0); if (k <= 0) return false; d += k; n -= k; }
		return true;
	}
	void client(SOCKET c)
	{
		DWORD attente = 60000;
		setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (char *)&attente, sizeof attente);
		BOOL oui = TRUE;
		setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (char *)&oui, sizeof oui);
		std::string b;
		char t[8192];
		for (;;) {
			size_t f;
			while ((f = b.find("\r\n\r\n")) == std::string::npos) {
				int k = recv(c, t, sizeof t, 0);
				if (k <= 0 || b.size() > 65536) { closesocket(c); return; }
				b.append(t, k);
			}
			Requete q;
			std::string e = b.substr(0, f);
			b.erase(0, f + 4);
			size_t l = e.find("\r\n");
			std::string p = e.substr(0, l);
			size_t a1 = p.find(' '), a2 = p.find(' ', a1 + 1);
			if (a1 == std::string::npos || a2 == std::string::npos) break;
			q.methode = p.substr(0, a1);
			q.chemin = p.substr(a1 + 1, a2 - a1 - 1);
			while (l != std::string::npos) {
				size_t d = l + 2;
				l = e.find("\r\n", d);
				std::string h = e.substr(d, l == std::string::npos ? l : l - d);
				size_t x = h.find(':');
				if (x == std::string::npos) continue;
				std::string k = h.substr(0, x), v = h.substr(x + 1);
				std::transform(k.begin(), k.end(), k.begin(), ::tolower);
				v.erase(0, v.find_first_not_of(' '));
				q.entetes[k] = v;
			}
			size_t n = (size_t)std::max(0, atoi(q.entetes["content-length"].c_str()));
			if (n > 40 << 20) break;
			while (b.size() < n) { int k = recv(c, t, sizeof t, 0); if (k <= 0) { closesocket(c); return; } b.append(t, k); }
			q.corps = b.substr(0, n);
			b.erase(0, n);
			Reponse r;
			try { r = traite(q); } catch (const std::exception &) { r.code = 400; r.corps = "{\"erreur\":\"Demande incomprise\"}"; }
			std::string h = "HTTP/1.1 " + std::to_string(r.code) + (r.code == 200 ? " OK" : " Non") + "\r\nContent-Type: " + r.type +
				"\r\nContent-Length: " + std::to_string(r.corps.size()) +
				"\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n" + r.plus + "\r\n";
			if (!envoie(c, h.data(), h.size()) || !envoie(c, r.corps.data(), r.corps.size())) break;
		}
		closesocket(c);
	}
};
