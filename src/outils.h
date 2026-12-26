#pragma once
#include <winsock2.h>
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <wincrypt.h>
#include <string>
#include <vector>
#include <mutex>
#include <fstream>
#include <filesystem>
#include <nlohmann/json.hpp>
using json = nlohmann::json;
namespace fs = std::filesystem;

inline std::wstring large(const std::string &s)
{
	int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
	std::wstring w(n, 0);
	MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
	return w;
}
inline std::string u8(const std::wstring &w)
{
	int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string s(n, 0);
	WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
	return s;
}
inline fs::path dossierWin(REFKNOWNFOLDERID id)
{
	PWSTR p = nullptr;
	fs::path r;
	if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
	CoTaskMemFree(p);
	return r;
}
inline fs::path donnees()
{
	static fs::path p = [] {
		fs::path d = dossierWin(FOLDERID_RoamingAppData) / L"Nacre Studio";
		std::error_code e;
		fs::create_directories(d, e);
		return d;
	}();
	return p;
}

// Les clés de stream sont chiffrées par Windows (DPAPI) : lisibles seulement par ta session, sur ce PC.
inline std::string chiffre(const std::string &s)
{
	DATA_BLOB a{(DWORD)s.size(), (BYTE *)s.data()}, b{};
	if (!CryptProtectData(&a, L"Nacre Studio", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b)) return "";
	static const char *h = "0123456789abcdef";
	std::string r;
	for (DWORD i = 0; i < b.cbData; i++) { r += h[b.pbData[i] >> 4]; r += h[b.pbData[i] & 15]; }
	LocalFree(b.pbData);
	return r;
}
inline std::string dechiffre(const std::string &x)
{
	std::string t;
	for (size_t i = 0; i + 1 < x.size(); i += 2) t += (char)strtol(x.substr(i, 2).c_str(), nullptr, 16);
	DATA_BLOB a{(DWORD)t.size(), (BYTE *)t.data()}, b{};
	if (t.empty() || !CryptUnprotectData(&a, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &b)) return "";
	std::string r((char *)b.pbData, b.cbData);
	SecureZeroMemory(b.pbData, b.cbData);
	LocalFree(b.pbData);
	return r;
}

inline bool ecritSur(const fs::path &p, const std::string &s)
{
	fs::path t = p;
	t += L".tmp";
	{
		std::ofstream f(t, std::ios::binary);
		f << s;
		if (!f.good()) return false;
	}
	return MoveFileExW(t.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
inline std::string lit(const fs::path &p)
{
	std::ifstream f(p, std::ios::binary);
	return {std::istreambuf_iterator<char>(f), {}};
}
inline std::string deBase64(const std::string &b)
{
	DWORD n = 0;
	std::string d;
	if (CryptStringToBinaryA(b.data(), (DWORD)b.size(), CRYPT_STRING_BASE64, nullptr, &n, nullptr, nullptr)) {
		d.resize(n);
		CryptStringToBinaryA(b.data(), (DWORD)b.size(), CRYPT_STRING_BASE64, (BYTE *)d.data(), &n, nullptr, nullptr);
	}
	return d;
}
inline std::string ressource(int id)
{
	HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
	if (!r) return "";
	return {(char *)LockResource(LoadResource(nullptr, r)), SizeofResource(nullptr, r)};
}
inline std::string hasard(int n)
{
	std::string r;
	BYTE b[64];
	HCRYPTPROV p;
	CryptAcquireContextW(&p, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT);
	CryptGenRandom(p, n, b);
	CryptReleaseContext(p, 0);
	for (int i = 0; i < n; i++) { char t[3]; sprintf(t, "%02x", b[i]); r += t; }
	return r;
}
inline std::string nomFichier(std::string s)
{
	std::string r;
	for (char c : s) r += (unsigned char)c < 32 || strchr("<>:\"/\\|?*", c) ? ' ' : c;
	while (!r.empty() && (r.back() == ' ' || r.back() == '.')) r.pop_back();
	while (!r.empty() && r[0] == ' ') r.erase(0, 1);
	return r;
}

// Mesures : processeur de ce programme, et carte NVIDIA par nvml.dll (fournie avec le pilote).
struct Mesure {
	struct U { unsigned gpu, mem; };
	HMODULE h = nullptr;
	void *dev = nullptr;
	int (*util)(void *, U *) = nullptr;
	int (*enc)(void *, unsigned *, unsigned *) = nullptr;
	ULONGLONG c0 = 0, t0 = 0;
	int coeurs = 1;
	Mesure()
	{
		SYSTEM_INFO s;
		GetSystemInfo(&s);
		coeurs = s.dwNumberOfProcessors;
		h = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (!h) return;
		auto init = (int (*)())GetProcAddress(h, "nvmlInit_v2");
		auto get = (int (*)(unsigned, void **))GetProcAddress(h, "nvmlDeviceGetHandleByIndex_v2");
		if (init && get && !init() && !get(0, &dev)) {
			util = (decltype(util))GetProcAddress(h, "nvmlDeviceGetUtilizationRates");
			enc = (decltype(enc))GetProcAddress(h, "nvmlDeviceGetEncoderUtilization");
		}
	}
	double cpu()
	{
		FILETIME a, b, k, u;
		GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u);
		auto v = [](FILETIME f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; };
		ULONGLONG c = v(k) + v(u), t = GetTickCount64();
		double r = t0 && t > t0 ? (c - c0) / 100.0 / (t - t0) / coeurs : 0;
		c0 = c, t0 = t;
		return r;
	}
	int encodeur() { unsigned u, p; return enc && !enc(dev, &u, &p) ? (int)u : -1; }
	int gpu() { U u; return util && !util(dev, &u) ? (int)u.gpu : -1; }
};
