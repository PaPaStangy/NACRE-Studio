// La webcam : cadrage, lumière, couleurs, netteté, forme et bord, en un seul passage sur la carte graphique.
#pragma once
#include <obs.h>
#include "analyse.h"
#include <atomic>
#include <cmath>
#include <algorithm>

inline std::atomic<bool> webcamBrute{false}; // vrai pendant l'aperçu « avant »

struct Webcam {
	obs_source_t *moi = nullptr;
	gs_effect_t *effet = nullptr;
	int forme = 0; // 0 large, 1 carré, 2 rond, 3 portrait
	bool miroir = false, envers = false;
	float zoom = 1, dx = 0, dy = 0, lum = 0, contraste = 0, ombres = 0, satur = 1, temp = 0, teinte = 0, nettete = 0, bord = 0, arrondi = 0;
	vec4 coul{};
	uint32_t l = 0, h = 0, sl = 0, sh = 0;

	static constexpr const char *SHADER = R"(
uniform float4x4 ViewProj; uniform texture2d image;
uniform float2 centre; uniform float2 portee; uniform float2 texel; uniform float2 taille;
uniform float4 regl; uniform float4 regl2; uniform float4 cadre; uniform float4 coulBord;
sampler_state s { Filter = Linear; AddressU = Clamp; AddressV = Clamp; };
struct V { float4 pos : POSITION; float2 uv : TEXCOORD0; };
V vs(V v) { V o; o.pos = mul(float4(v.pos.xyz, 1.0), ViewProj); o.uv = v.uv; return o; }
float4 ps(V v) : TARGET {
	float2 u = centre + (v.uv - float2(0.5, 0.5)) * portee;
	float4 c = image.Sample(s, u);
	float3 voisins = image.Sample(s, u + float2(texel.x, 0.0)).rgb + image.Sample(s, u - float2(texel.x, 0.0)).rgb + image.Sample(s, u + float2(0.0, texel.y)).rgb + image.Sample(s, u - float2(0.0, texel.y)).rgb;
	float3 k = c.rgb + (c.rgb * 4.0 - voisins) * regl2.z;
	k = max(k * regl.x, float3(0.0, 0.0, 0.0));
	k = pow(k, float3(regl.z, regl.z, regl.z));
	k = (k - float3(0.5, 0.5, 0.5)) * regl.y + float3(0.5, 0.5, 0.5);
	k = k * float3(1.0 + regl2.x, 1.0 + regl2.y, 1.0 - regl2.x);
	float g = dot(k, float3(0.2126, 0.7152, 0.0722));
	k = saturate(float3(g, g, g) + (k - float3(g, g, g)) * regl.w);
	float2 q = abs((v.uv - float2(0.5, 0.5)) * taille) - taille * 0.5 + float2(cadre.x, cadre.x);
	float d = length(max(q, float2(0.0, 0.0))) + min(max(q.x, q.y), 0.0) - cadre.x;
	float b = saturate(d + cadre.y + 0.5) * cadre.z;
	float a = (c.a + (1.0 - c.a) * b) * saturate(0.5 - d);
	return float4(k + (coulBord.rgb - k) * b, a);
}
technique Draw { pass { vertex_shader = vs(v); pixel_shader = ps(v); } }
)";
	static float n(obs_data_t *d, const char *k) { return (float)obs_data_get_double(d, k); }
	void regle(obs_data_t *d)
	{
		forme = (int)obs_data_get_int(d, "forme");
		miroir = obs_data_get_bool(d, "miroir");
		envers = obs_data_get_bool(d, "envers");
		zoom = std::max(1.f, n(d, "zoom") / 100), dx = n(d, "dx") / 100, dy = n(d, "dy") / 100;
		lum = std::pow(2.f, n(d, "lum") / 60), contraste = 1 + n(d, "contraste") / 140, ombres = std::pow(2.f, -n(d, "ombres") / 90);
		satur = 1 + n(d, "satur") / 100, temp = forceTemp(n(d, "temp")), teinte = forceTeinte(n(d, "teinte")), nettete = n(d, "nettete") / 120;
		bord = n(d, "bord") / 100, arrondi = n(d, "arrondi") / 100;
		vec4_from_rgba(&coul, (uint32_t)obs_data_get_int(d, "bordCoul"));
	}
	static float rapport(int f) { return f == 1 || f == 2 ? 1.f : f == 3 ? .75f : 16.f / 9; }
	void mesure()
	{
		obs_source_t *c = obs_filter_get_target(moi);
		sl = obs_source_get_base_width(c), sh = obs_source_get_base_height(c);
		if (!sl || !sh) { l = h = 0; return; }
		float r = rapport(forme);
		h = sh, l = (uint32_t)std::lround(sh * r);
		if (l > sl) l = sl, h = (uint32_t)std::lround(sl / r);
	}
	void rend()
	{
		if (webcamBrute || !effet || !l) { obs_source_skip_video_filter(moi); return; }
		if (!obs_source_process_filter_begin(moi, GS_RGBA, OBS_NO_DIRECT_RENDERING)) return;
		auto v2 = [&](const char *k, float a, float b) { vec2 v; vec2_set(&v, a, b); gs_effect_set_vec2(gs_effect_get_param_by_name(effet, k), &v); };
		auto v4 = [&](const char *k, float a, float b, float c, float e) { vec4 v; vec4_set(&v, a, b, c, e); gs_effect_set_vec4(gs_effect_get_param_by_name(effet, k), &v); };
		float px = l / (zoom * sl), py = h / (zoom * sh);
		v2("centre", .5f + dx * (1 - px) / 2, .5f + dy * (1 - py) / 2);
		v2("portee", (miroir != envers) ? -px : px, envers ? -py : py);
		v2("texel", 1.f / sl, 1.f / sh);
		v2("taille", (float)l, (float)h);
		float m = (float)std::min(l, h), ray = forme == 2 ? m / 2 : arrondi * m / 2, b = bord * m;
		v4("regl", lum, contraste, ombres, satur);
		v4("regl2", temp, teinte, nettete, 0);
		v4("cadre", ray, b, b > 0 ? 1.f : 0.f, 0);
		gs_effect_set_vec4(gs_effect_get_param_by_name(effet, "coulBord"), &coul);
		obs_source_process_filter_end(moi, effet, l, h);
	}
	static void enregistre()
	{
		static obs_source_info i = {};
		i.id = "nacre_webcam";
		i.type = OBS_SOURCE_TYPE_FILTER;
		i.output_flags = OBS_SOURCE_VIDEO;
		i.get_name = [](void *) { return "Webcam"; };
		i.create = [](obs_data_t *d, obs_source_t *s) -> void * {
			auto w = new Webcam;
			w->moi = s;
			char *err = nullptr;
			obs_enter_graphics();
			w->effet = gs_effect_create(SHADER, "nacre-webcam", &err);
			obs_leave_graphics();
			if (!w->effet) blog(LOG_ERROR, "[Nacre Studio] webcam : %s", err ? err : "?");
			bfree(err);
			w->regle(d);
			return w;
		};
		i.destroy = [](void *p) { auto w = (Webcam *)p; obs_enter_graphics(); gs_effect_destroy(w->effet); obs_leave_graphics(); delete w; };
		i.update = [](void *p, obs_data_t *d) { ((Webcam *)p)->regle(d); };
		i.video_tick = [](void *p, float) { ((Webcam *)p)->mesure(); };
		i.get_width = [](void *p) -> uint32_t { auto w = (Webcam *)p; return webcamBrute ? w->sl : w->l; };
		i.get_height = [](void *p) -> uint32_t { auto w = (Webcam *)p; return webcamBrute ? w->sh : w->h; };
		i.video_render = [](void *p, gs_effect_t *) { ((Webcam *)p)->rend(); };
		obs_register_source_s(&i, sizeof i);
	}
};
