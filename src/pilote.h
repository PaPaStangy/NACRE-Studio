// Les réglages internes de la caméra (exposition, mise au point…), par l'interface standard de Windows.
// Idée du verrouillage de la mise au point : projet libre FocusUF.
#pragma once
#include "outils.h"
#define NO_DSHOW_STRSAFE
#include <dshow.h>
#include <map>

class Pilote {
public:
	struct P { const char *id; bool camera; long num; };
	// "camera" : IAMCameraControl, sinon IAMVideoProcAmp. 13 = fréquence du courant (50 Hz en France).
	static const std::vector<P> &liste()
	{
		static const std::vector<P> l = {{"expo", true, CameraControl_Exposure}, {"point", true, CameraControl_Focus}, {"gain", false, VideoProcAmp_Gain}, {"blanc", false, VideoProcAmp_WhiteBalance}, {"contrejour", false, VideoProcAmp_BacklightCompensation}, {"courant", false, 13}, {"lumiere", false, VideoProcAmp_Brightness}, {"contraste", false, VideoProcAmp_Contrast}, {"satur", false, VideoProcAmp_Saturation}, {"nettete", false, VideoProcAmp_Sharpness}};
		return l;
	}
	~Pilote() { ferme(); }
	bool ouvre(const std::string &appareil)
	{
		if (essai) return true;
		if (f && appareil == ouvert) return true;
		ferme();
		// Identifiant d'OBS : « nom:chemin », avec # et : protégés
		size_t p = appareil.find(':');
		if (p == std::string::npos) return false;
		auto clair = [](std::string s) { for (auto [a, b] : {std::pair{"#3A", ":"}, std::pair{"#22", "#"}}) for (size_t i = 0; (i = s.find(a, i)) != std::string::npos; i++) s.replace(i, 3, b); return s; };
		std::wstring nom = large(clair(appareil.substr(0, p))), chemin = large(clair(appareil.substr(p + 1)));
		ICreateDevEnum *e = nullptr;
		IEnumMoniker *m = nullptr;
		if (FAILED(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, (void **)&e))) return false;
		if (e->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &m, 0) == S_OK) {
			IMoniker *k = nullptr;
			while (!f && m->Next(1, &k, nullptr) == S_OK) {
				IPropertyBag *b = nullptr;
				if (SUCCEEDED(k->BindToStorage(nullptr, nullptr, IID_IPropertyBag, (void **)&b))) {
					auto lit = [&](const wchar_t *q) { VARIANT v; VariantInit(&v); std::wstring r; if (SUCCEEDED(b->Read(q, &v, nullptr)) && v.vt == VT_BSTR) r = v.bstrVal; VariantClear(&v); return r; };
					std::wstring c = lit(L"DevicePath");
					if (chemin.empty() ? lit(L"FriendlyName") == nom : !_wcsicmp(c.c_str(), chemin.c_str())) k->BindToObject(nullptr, nullptr, IID_IBaseFilter, (void **)&f);
					b->Release();
				}
				k->Release();
			}
			m->Release();
		}
		e->Release();
		if (!f) return false;
		f->QueryInterface(IID_IAMCameraControl, (void **)&cc);
		f->QueryInterface(IID_IAMVideoProcAmp, (void **)&va);
		ouvert = appareil;
		return true;
	}
	void ferme()
	{
		if (cc) cc->Release();
		if (va) va->Release();
		if (f) f->Release();
		cc = nullptr, va = nullptr, f = nullptr;
		ouvert.clear();
	}
	// { min, max, pas, usine, auto possible, valeur, auto en marche } ou null si la caméra ne connaît pas ce réglage
	json lis(const std::string &id)
	{
		if (essai) return faux.contains(id) ? faux[id] : json();
		for (auto &p : liste()) if (id == p.id) {
			long a, b, c, d, fl, v, fv;
			HRESULT h = p.camera ? (cc ? cc->GetRange(p.num, &a, &b, &c, &d, &fl) : E_FAIL) : (va ? va->GetRange(p.num, &a, &b, &c, &d, &fl) : E_FAIL);
			if (FAILED(h) || b <= a) return nullptr;
			h = p.camera ? cc->Get(p.num, &v, &fv) : va->Get(p.num, &v, &fv);
			if (FAILED(h)) v = d, fv = 0;
			return {{"min", a}, {"max", b}, {"pas", std::max(1L, c)}, {"usine", d}, {"peutAuto", (fl & 1) != 0}, {"peutMain", (fl & 2) != 0}, {"v", v}, {"auto", (fv & 1) != 0}};
		}
		return nullptr;
	}
	bool met(const std::string &id, long v, bool autom)
	{
		if (essai) { if (!faux.contains(id)) return false; faux[id]["v"] = v; faux[id]["auto"] = autom; return true; }
		for (auto &p : liste()) if (id == p.id) return SUCCEEDED(p.camera ? (cc ? cc->Set(p.num, v, autom ? 1 : 2) : E_FAIL) : (va ? va->Set(p.num, v, autom ? 1 : 2) : E_FAIL));
		return false;
	}
	json tout()
	{
		json r = json::object();
		for (auto &p : liste()) if (json j = lis(p.id); !j.is_null()) r[p.id] = j;
		return r;
	}
	bool essai = false;
	json faux = json::parse(R"({"expo":{"min":-11,"max":-2,"pas":1,"usine":-5,"peutAuto":true,"peutMain":true,"v":-5,"auto":true},"point":{"min":0,"max":250,"pas":5,"usine":0,"peutAuto":true,"peutMain":true,"v":35,"auto":true},"gain":{"min":0,"max":255,"pas":1,"usine":0,"peutAuto":false,"peutMain":true,"v":40,"auto":false},"blanc":{"min":2000,"max":6500,"pas":1,"usine":4000,"peutAuto":true,"peutMain":true,"v":4100,"auto":true},"contrejour":{"min":0,"max":1,"pas":1,"usine":0,"peutAuto":false,"peutMain":true,"v":0,"auto":false},"courant":{"min":0,"max":2,"pas":1,"usine":2,"peutAuto":false,"peutMain":true,"v":2,"auto":false}})");

private:
	std::string ouvert;
	IBaseFilter *f = nullptr;
	IAMCameraControl *cc = nullptr;
	IAMVideoProcAmp *va = nullptr;
};
