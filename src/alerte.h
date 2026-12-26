// Les alertes : dessinées ici une seule fois par alerte, puis simplement posées dans l'image.
#pragma once
#include <obs.h>
#include "outils.h"
#include <util/platform.h>
#include <string>
#include <vector>
#include <deque>
#include <mutex>
#include <cmath>
#include <algorithm>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include <stb/stb_truetype.h>
#pragma GCC diagnostic pop

struct Alerte { std::string titre, texte; uint32_t coul = 0x8b6cff; float duree = 6; bool son = true; };

class Alertes {
public:
	static constexpr int L = 1000, H = 240;
	std::mutex v;
	std::deque<Alerte> file;
	std::string gras, normal; // fichiers de police
	bool enCours = false;
	std::string titreEnCours;

	void ajoute(Alerte a) { std::lock_guard l(v); if (file.size() < 30) file.push_back(std::move(a)); }
	void vide() { std::lock_guard l(v); file.clear(); t = 1e9; }

	static Alertes &unique() { static Alertes a; return a; }

	static void enregistre()
	{
		static obs_source_info i = {};
		i.id = "nacre_alerte";
		i.type = OBS_SOURCE_TYPE_INPUT;
		i.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_AUDIO;
		i.get_name = [](void *) { return "Alertes"; };
		i.create = [](obs_data_t *, obs_source_t *s) -> void * { unique().src = s; return &unique(); };
		i.destroy = [](void *) { auto &a = unique(); obs_enter_graphics(); gs_texture_destroy(a.tex); a.tex = nullptr; obs_leave_graphics(); a.src = nullptr; };
		i.get_width = [](void *) -> uint32_t { return L; };
		i.get_height = [](void *) -> uint32_t { return H; };
		i.video_tick = [](void *, float s) { unique().avance(s); };
		i.video_render = [](void *, gs_effect_t *e) { unique().rend(e); };
		obs_register_source_s(&i, sizeof i);
	}

private:
	obs_source_t *src = nullptr;
	gs_texture_t *tex = nullptr;
	Alerte cour;
	float t = 1e9;

	void avance(float s)
	{
		std::lock_guard l(v);
		t += s;
		if (t < cour.duree + .4f) return;
		if (file.empty()) { enCours = false; return; }
		cour = file.front();
		file.pop_front();
		t = 0;
		enCours = true;
		titreEnCours = cour.titre;
		auto px = dessine(cour);
		obs_enter_graphics();
		gs_texture_destroy(tex);
		const uint8_t *d = px.data();
		tex = gs_texture_create(L, H, GS_RGBA, 1, &d, 0);
		obs_leave_graphics();
		if (cour.son) sonne();
	}
	void rend(gs_effect_t *e)
	{
		if (!tex || t >= cour.duree) return;
		float a = std::min({1.f, t / .3f, (cour.duree - t) / .3f});
		a = std::max(0.f, a);
		float d = (1 - a * a * (3 - 2 * a)) * 60;
		gs_effect_set_texture(gs_effect_get_param_by_name(e, "image"), tex);
		gs_matrix_push();
		gs_matrix_translate3f(0, d, 0); // glisse vers sa place
		gs_draw_sprite(tex, 0, L, (uint32_t)std::max(1.f, H - d));
		gs_matrix_pop();
	}
	void sonne()
	{
		static std::vector<float> s;
		if (s.empty()) {
			s.resize(48000);
			for (int i = 0; i < 48000; i++) {
				double x = i / 48000.0, y = x - .13, r = 0;
				auto note = [](double u, double f) { return u < 0 ? 0 : std::sin(6.28318 * f * u) * std::exp(-u * 5) * std::min(1.0, u * 200); };
				r = note(x, 659.25) + note(x, 1318.5) * .3 + note(y, 987.77) + note(y, 1975.5) * .25;
				s[i] = (float)(r * .16);
			}
		}
		obs_source_audio a = {};
		a.data[0] = (const uint8_t *)s.data();
		a.data[1] = (const uint8_t *)s.data();
		a.frames = 48000;
		a.speakers = SPEAKERS_STEREO;
		a.format = AUDIO_FORMAT_FLOAT_PLANAR;
		a.samples_per_sec = 48000;
		a.timestamp = os_gettime_ns();
		if (src) obs_source_output_audio(src, &a);
	}

	/* ---------- dessin ---------- */
	struct Police { std::string d; stbtt_fontinfo f{}; bool ok = false; };
	Police pg, pn;
	static bool lis(Police &p, const std::string &f)
	{
		if (p.ok) return true;
		p.d = lit(fs::path(large(f)));
		if (p.d.size() < 1000) return false;
		return p.ok = stbtt_InitFont(&p.f, (const unsigned char *)p.d.data(), 0);
	}
	static std::vector<int> points(const std::string &s)
	{
		std::vector<int> r;
		for (size_t i = 0; i < s.size();) {
			unsigned char c = s[i];
			int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4, p = c < 0x80 ? c : c & (0xFF >> (n + 1));
			for (int k = 1; k < n && i + k < s.size(); k++) p = p << 6 | (s[i + k] & 63);
			r.push_back(p);
			i += n;
		}
		return r;
	}
	using Px = std::vector<uint8_t>;
	static float largeur(Police &p, const std::vector<int> &t, float e)
	{
		float x = 0;
		for (int c : t) { if (!stbtt_FindGlyphIndex(&p.f, c)) continue; int a, b; stbtt_GetCodepointHMetrics(&p.f, c, &a, &b); x += a * e; }
		return x;
	}
	// Écrit une ligne ; réduit la taille, puis coupe avec « … » si c'est trop long.
	static void ecrit(Px &px, Police &p, const std::string &s, float taille, float mini, float x, float y, float maxi, uint32_t coul)
	{
		if (!p.ok) return;
		auto t = points(s);
		float e = stbtt_ScaleForPixelHeight(&p.f, taille);
		while (taille > mini && largeur(p, t, e) > maxi) { taille -= 2; e = stbtt_ScaleForPixelHeight(&p.f, taille); }
		if (largeur(p, t, e) > maxi) { while (!t.empty() && largeur(p, t, e) > maxi - taille * .5f) t.pop_back(); t.push_back(0x2026); }
		for (int c : t) {
			int g = stbtt_FindGlyphIndex(&p.f, c);
			if (!g) continue; // signe absent de la police (emoji)
			int l, h, ox, oy, a, b;
			unsigned char *m = stbtt_GetGlyphBitmapSubpixel(&p.f, e, e, x - std::floor(x), 0, g, &l, &h, &ox, &oy);
			for (int j = 0; j < h; j++) for (int i = 0; i < l; i++) {
				int X = (int)x + ox + i, Y = (int)y + oy + j;
				if (X < 0 || Y < 0 || X >= L || Y >= H) continue;
				float k = m[j * l + i] / 255.f;
				uint8_t *q = &px[(Y * L + X) * 4];
				for (int z = 0; z < 3; z++) q[z] = (uint8_t)(q[z] + ((coul >> (16 - 8 * z) & 255) - q[z]) * k);
			}
			if (m) stbtt_FreeBitmap(m, nullptr);
			stbtt_GetGlyphHMetrics(&p.f, g, &a, &b);
			x += a * e;
		}
	}
	Px dessine(const Alerte &a)
	{
		Px px(L * H * 4, 0);
		lis(pg, gras);
		lis(pn, normal);
		auto boite = [&](float x0, float y0, float x1, float y1, float r, uint32_t c, float force) {
			for (int y = (int)y0 - 1; y <= (int)y1; y++) for (int x = (int)x0 - 1; x <= (int)x1; x++) {
				if (x < 0 || y < 0 || x >= L || y >= H) continue;
				float qx = std::fabs(x + .5f - (x0 + x1) / 2) - (x1 - x0) / 2 + r, qy = std::fabs(y + .5f - (y0 + y1) / 2) - (y1 - y0) / 2 + r;
				float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r, k = std::clamp(.5f - d, 0.f, 1.f) * force;
				if (k <= 0) continue;
				uint8_t *q = &px[(y * L + x) * 4];
				float a0 = q[3] / 255.f, a1 = k + a0 * (1 - k);
				for (int z = 0; z < 3; z++) q[z] = (uint8_t)(((c >> (16 - 8 * z) & 255) * k + q[z] * a0 * (1 - k)) / a1);
				q[3] = (uint8_t)(a1 * 255 + .5f);
			}
		};
		boite(10, 10, L - 10, H - 10, 34, 0x1f1d27, .96f);
		boite(38, 44, 54, H - 44, 8, a.coul, 1);
		bool deux = !a.texte.empty();
		ecrit(px, pg, a.titre, 88, 50, 84, deux ? 114 : 150, L - 130, 0xffffff);
		if (deux) ecrit(px, pn, a.texte, 58, 42, 84, 184, L - 130, 0xd4cfe2);
		return px;
	}
};
