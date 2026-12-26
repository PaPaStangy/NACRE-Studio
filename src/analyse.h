// Analyse d'une image de webcam et calcul des meilleurs réglages. Aucun envoi : tout se passe sur ce PC.
// Détection du visage : libfacedetection de Shiqi Yu (licence BSD 3 clauses).
#pragma once
#include <visage/facedetectcnn.h>
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdint>

struct Photo { int l = 0, h = 0; std::vector<uint8_t> px; bool ok() const { return l > 0 && h > 0 && px.size() == (size_t)l * h * 4; } }; // RGBA
using Coul = std::array<float, 3>;

// Déformation des curseurs de couleur : précis au milieu, puissants aux extrémités. La même que sur la carte graphique.
inline float forceTemp(float v) { float a = std::fabs(v) / 100; return v / 500 * (1 + 1.5f * a * a); }
inline float forceTeinte(float v) { float a = std::fabs(v) / 100; return -v / 600 * (1 + 1.2f * a * a); }

struct Reglage { float lum = 0, contraste = 0, ombres = 0, satur = 0, temp = 0, teinte = 0, nettete = 0, zoom = 100, dx = 0, dy = 0; };
// Le même calcul que le filtre de la webcam, sur un point
inline Coul applique(Coul c, const Reglage &r)
{
	float m = std::pow(2.f, r.lum / 60), g = std::pow(2.f, -r.ombres / 90), k = 1 + r.contraste / 140, t = forceTemp(r.temp), v = forceTeinte(r.teinte), s = 1 + r.satur / 100;
	for (auto &x : c) x = (std::pow(std::max(x * m, 0.f), g) - .5f) * k + .5f;
	c[0] *= 1 + t, c[1] *= 1 + v, c[2] *= 1 - t;
	float y = c[0] * .2126f + c[1] * .7152f + c[2] * .0722f;
	for (auto &x : c) x = std::clamp(y + (x - y) * s, 0.f, 1.f);
	return c;
}
inline float luma(const Coul &c) { return c[0] * .2126f + c[1] * .7152f + c[2] * .0722f; }

struct Visage { bool vu = false; float x = 0, y = 0, l = 0, h = 0, pente = 0, sur = 0; int combien = 0; }; // fractions de l'image
struct Mesures {
	Visage v;
	float visage = 0, fond = 0, p5 = 0, p95 = 0, brule = 0, bruit = 0, flou = 0, vacille = 0;
	Coul peau{}, gris{};
	float poidsGris = 0;
	std::vector<Coul> tout, pts; // échantillons
};

inline float mediane(std::vector<float> v, float q = .5f)
{
	if (v.empty()) return 0;
	size_t k = std::min(v.size() - 1, (size_t)(v.size() * q));
	std::nth_element(v.begin(), v.begin() + k, v.end());
	return v[k];
}
inline Coul medianeC(const std::vector<Coul> &p)
{
	Coul r{};
	for (int i = 0; i < 3; i++) { std::vector<float> v; for (auto &c : p) v.push_back(c[i]); r[i] = mediane(std::move(v)); }
	return r;
}
inline Visage chercheVisage(const Photo &p)
{
	Visage r;
	if (!p.ok()) return r;
	int l = std::min(480, p.l), h = std::max(32, p.h * l / p.l);
	std::vector<uint8_t> b((size_t)l * h * 3);
	for (int y = 0; y < h; y++) for (int x = 0; x < l; x++) { // réduction par moyenne
		int x0 = x * p.l / l, x1 = std::max(x0 + 1, (x + 1) * p.l / l), y0 = y * p.h / h, y1 = std::max(y0 + 1, (y + 1) * p.h / h), s[3] = {}, n = 0;
		for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++, n++) for (int k = 0; k < 3; k++) s[k] += p.px[((size_t)j * p.l + i) * 4 + 2 - k];
		for (int k = 0; k < 3; k++) b[((size_t)y * l + x) * 3 + k] = (uint8_t)(s[k] / n);
	}
	std::vector<unsigned char> tampon(FACEDETECTION_RESULT_BUFFER_SIZE);
	int *q = facedetect_cnn(tampon.data(), b.data(), l, h, l * 3);
	float mieux = 0;
	for (int i = 0; q && i < *q; i++) {
		short *f = (short *)(q + 1) + FACEDETECTION_RESULT_STRIDE_SHORTS * i;
		if (f[0] < 65 || f[3] < l * .035f) continue;
		r.combien++;
		if (float n = f[0] * std::sqrt((float)f[3] * f[4]); n > mieux) {
			mieux = n;
			r.vu = true, r.sur = f[0] / 100.f;
			r.x = f[1] / (float)l, r.y = f[2] / (float)h, r.l = f[3] / (float)l, r.h = f[4] / (float)h;
			float dx = f[7] - f[5], dy = f[8] - f[6]; // les deux yeux
			r.pente = std::fabs(dx) > 1 ? std::atan2(dy, dx) * 57.2958f : 0;
			if (r.pente > 90) r.pente -= 180;
			if (r.pente < -90) r.pente += 180;
		}
	}
	return r;
}

inline Mesures mesurePhotos(const std::vector<Photo> &ph)
{
	Mesures m;
	if (ph.empty() || !ph.back().ok()) return m;
	const Photo &p = ph.back();
	// Visage : milieu des images, pour ne pas suivre un mouvement
	std::vector<Visage> vs;
	for (size_t i = 0; i < ph.size(); i += std::max<size_t>(1, ph.size() / 5)) if (auto v = chercheVisage(ph[i]); v.vu) vs.push_back(v);
	if (!vs.empty() && vs.size() * 2 >= (ph.size() + std::max<size_t>(1, ph.size() / 5) - 1) / std::max<size_t>(1, ph.size() / 5)) {
		auto med = [&](float Visage::*c) { std::vector<float> a; for (auto &v : vs) a.push_back(v.*c); return mediane(a); };
		m.v = vs.back();
		m.v.x = med(&Visage::x), m.v.y = med(&Visage::y), m.v.l = med(&Visage::l), m.v.h = med(&Visage::h), m.v.pente = med(&Visage::pente);
	}
	auto pt = [&](const Photo &q, int x, int y) { const uint8_t *a = &q.px[((size_t)y * q.l + x) * 4]; return Coul{a[0] / 255.f, a[1] / 255.f, a[2] / 255.f}; };
	std::vector<Coul> peau, gris;
	std::vector<float> lv, lf, lt;
	int brule = 0, n = 0, pas = std::max(1, p.l / 90);
	Visage &v = m.v;
	for (int y = pas / 2; y < p.h; y += pas) for (int x = pas / 2; x < p.l; x += pas) {
		Coul c = pt(p, x, y);
		float Y = luma(c), hi = std::max({c[0], c[1], c[2]}), lo = std::min({c[0], c[1], c[2]});
		m.tout.push_back(c);
		lt.push_back(Y);
		n++;
		if (hi > .985f && lo > .9f) brule++;
		float u = x / (float)p.l, w = y / (float)p.h;
		bool pres = v.vu && u > v.x - v.l * .5f && u < v.x + v.l * 1.5f && w > v.y - v.h * .4f;
		if (!pres) lf.push_back(Y);
		if (!pres && Y > .12f && hi < .95f && hi - lo < .4f * hi) { gris.push_back(c); if (hi - lo < .2f * hi) gris.push_back(c); } // les plus neutres comptent double
	}
	if (v.vu) {
		// Joues, nez et front : au milieu du visage, sans les cheveux ni le fond
		int x0 = (int)((v.x + v.l * .22f) * p.l), x1 = (int)((v.x + v.l * .78f) * p.l), y0 = (int)((v.y + v.h * .25f) * p.h), y1 = (int)((v.y + v.h * .78f) * p.h), q = std::max(1, (x1 - x0) / 26);
		for (int y = std::max(0, y0); y < std::min(p.h, y1); y += q) for (int x = std::max(0, x0); x < std::min(p.l, x1); x += q) { Coul c = pt(p, x, y); m.pts.push_back(c); lv.push_back(luma(c)); }
		// La peau : on garde les tons du milieu, sans yeux, reflets ni ombres
		float a = mediane(lv, .3f), b = mediane(lv, .85f);
		for (auto &c : m.pts) if (float Y = luma(c); Y >= a && Y <= b && std::max({c[0], c[1], c[2]}) < .96f) peau.push_back(c); // une peau brûlée ne dit plus sa couleur
		if (peau.size() * 5 > m.pts.size()) m.peau = medianeC(peau);
		m.visage = mediane(lv, .55f);
	} else m.visage = mediane(lt);
	m.fond = mediane(lf);
	m.p5 = mediane(lt, .05f), m.p95 = mediane(lt, .95f);
	m.brule = n ? brule / (float)n : 0;
	m.gris = medianeC(gris);
	m.poidsGris = n ? std::min(1.f, gris.size() / (n * .25f)) : 0;
	// Netteté du visage : force des contours fins, comparée au grain
	int X0 = v.vu ? (int)(v.x * p.l) : p.l / 4, X1 = v.vu ? (int)((v.x + v.l) * p.l) : p.l * 3 / 4, Y0 = v.vu ? (int)(v.y * p.h) : p.h / 4, Y1 = v.vu ? (int)((v.y + v.h) * p.h) : p.h * 3 / 4;
	double s2 = 0;
	int k = 0;
	for (int y = std::max(2, Y0); y < std::min(p.h - 2, Y1); y++) for (int x = std::max(2, X0); x < std::min(p.l - 2, X1); x++, k++) { float d = 4 * luma(pt(p, x, y)) - luma(pt(p, x - 2, y)) - luma(pt(p, x + 2, y)) - luma(pt(p, x, y - 2)) - luma(pt(p, x, y + 2)); s2 += d * d; }
	// Grain et scintillement : ce qui change d'une image à l'autre
	std::vector<float> dif, moy;
	for (size_t i = 0; i < ph.size(); i++) {
		if (!ph[i].ok() || ph[i].l != p.l || ph[i].h != p.h) continue;
		double t = 0;
		int c = 0;
		std::vector<float> d;
		for (int y = 5; y < p.h; y += 9) for (int x = 5; x < p.l; x += 9, c++) { float Y = luma(pt(ph[i], x, y)); t += Y; if (i && ph[i - 1].l == p.l && ph[i - 1].h == p.h) d.push_back(std::fabs(Y - luma(pt(ph[i - 1], x, y)))); }
		moy.push_back((float)(t / std::max(1, c)));
		if (!d.empty()) dif.push_back(mediane(d));
	}
	m.bruit = mediane(dif);
	if (moy.size() > 4) { double e = 0; for (size_t i = 1; i + 1 < moy.size(); i++) { double d = moy[i] - (moy[i - 1] + moy[i + 1]) / 2; e += d * d; } m.vacille = (float)std::sqrt(e / (moy.size() - 2)); }
	m.flou = k ? (float)std::sqrt(std::max(0.0, s2 / k - 20.0 * m.bruit * m.bruit)) / std::max(.08f, m.visage) : 0;
	return m;
}

// Écart de la peau par rapport à la ligne des teintes naturelles. Elle est la même pour toutes les couleurs de peau.
inline float ecartPeau(const Coul &c, float &force)
{
	float cb = -.1146f * c[0] - .3854f * c[1] + .5f * c[2], cr = .5f * c[0] - .4542f * c[1] - .0458f * c[2], y = std::max(.05f, luma(c));
	force = std::hypot(cb, cr) / y;
	return std::atan2(cr, cb) * 57.2958f - 128.f;
}

inline Reglage calcule(const Mesures &m, int l, int h, int forme)
{
	Reglage r;
	/* 1. couleurs : peau naturelle et objets gris vraiment gris, avec le moins de changement possible */
	auto cout = [&](float t, float v) {
		Reglage e;
		e.temp = t, e.teinte = v;
		float c = (t * t + v * v * 1.4f) / (m.v.vu && luma(m.peau) > .03f ? 40000.f : 6000.f); // sans visage, on reste prudent
		if (m.v.vu && luma(m.peau) > .03f) {
			float f, a = ecartPeau(applique(m.peau, e), f);
			a = std::max(0.f, std::fabs(a) - 5) / 22;
			float g = std::max(0.f, f - .34f) * 6 + std::max(0.f, .11f - f) * 9;
			c += a * a * 1.6f + g * g;
		}
		if (m.poidsGris > .05f) {
			Coul g = applique(m.gris, e);
			float y = std::max(.05f, luma(g)), dr = (g[0] - g[1]) / y, db = (g[2] - g[1]) / y;
			c += m.poidsGris * (m.v.vu ? 2.2f : 4.f) * (dr * dr + db * db);
		}
		return c;
	};
	float mieux = cout(0, 0);
	for (int t = -100; t <= 100; t += 4) for (int v = -80; v <= 80; v += 4) if (float c = cout(t, v); c < mieux - .0004f) mieux = c, r.temp = t, r.teinte = v;
	if (std::fabs(r.temp) < 7) r.temp = 0;
	if (std::fabs(r.teinte) < 7) r.teinte = 0;

	/* 2. lumière du visage. On corrige seulement ce qui est vraiment trop sombre ou trop clair :
	   le but n'est jamais d'éclaircir une peau foncée. */
	auto visage = [&] { std::vector<float> a; for (auto &c : m.v.vu ? m.pts : m.tout) a.push_back(luma(applique(c, r))); return mediane(a, .55f); };
	auto haut = [&] { std::vector<float> a; for (auto &c : m.v.vu ? m.pts : m.tout) a.push_back(luma(applique(c, r))); return mediane(a, .95f); };
	float maxi = m.bruit > .02f ? 45.f : 75.f;
	bool contre = m.fond > m.visage + .18f;
	if (visage() < .40f) {
		// Contre-jour : on ouvre les ombres pour garder le fond. Sinon, on monte d'abord la lumière.
		float &un = contre ? r.ombres : r.lum, &deux = contre ? r.lum : r.ombres;
		while (un < maxi && visage() < .45f) un += 3;
		while (deux < maxi * (contre ? .5f : .8f) && visage() < .45f) deux += 3;
	} else if (visage() > .70f || haut() > .985f) while (r.lum > -50 && (visage() > .66f || haut() > .97f)) r.lum -= 3;

	/* 3. contraste et force des couleurs */
	std::vector<float> a;
	for (auto &c : m.tout) a.push_back(luma(applique(c, r)));
	float ecart = mediane(a, .95f) - mediane(a, .05f);
	if (ecart < .5f) r.contraste = std::min(28.f, std::round((.5f - ecart) * 110));
	r.contraste = std::max(r.contraste, std::round(r.ombres * .25f)); // ouvrir les ombres ternit l'image : on rend un peu de relief
	if (ecart > .93f && !r.ombres && m.brule > .02f) r.contraste = -8;
	if (m.v.vu && luma(m.peau) > .03f) {
		float f;
		auto forceP = [&] { ecartPeau(applique(m.peau, r), f); return f; };
		if (forceP() < .15f) while (r.satur < 14 && forceP() < .17f) r.satur += 2;
		else if (forceP() > .36f) while (r.satur > -24 && forceP() > .33f) r.satur -= 2;
		else r.satur = 4;
	}
	/* 4. netteté : jamais sur une image pleine de grain */
	r.nettete = m.bruit > .025f ? 0 : m.bruit > .012f ? 8 : m.flou < .16f ? 32 : m.flou < .4f ? 22 : 12;

	/* 5. cadrage : les yeux un peu au-dessus du milieu, sans trop grossir l'image */
	if (m.v.vu) {
		float R = forme == 1 || forme == 2 ? 1.f : forme == 3 ? .75f : 16.f / 9, H = (float)h, L = h * R;
		if (L > l) L = (float)l, H = l / R;
		float voulu = forme == 2 ? .46f : forme ? .42f : .36f, ph = std::clamp(m.v.h / voulu, H / h / 2.f, H / h);
		if (H / h / ph < 1.08f) ph = H / h; // trop peu pour valoir le coup
		float z = H / h / ph, pl = L / l / z, cx = m.v.x + m.v.l / 2, cy = m.v.y + m.v.h / 2 + (.5f - .45f) * ph;
		r.zoom = std::round(z * 100);
		auto place = [](float c, float p) { return p > .995f ? 0.f : std::clamp(std::round((c - .5f) / ((1 - p) / 2) * 100), -100.f, 100.f); };
		r.dx = place(cx, pl), r.dy = place(cy, ph);
	}
	return r;
}
