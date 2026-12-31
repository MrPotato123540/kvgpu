// SPDX-License-Identifier: Apache-2.0
// How many bits each intermediate value needs (task F2.4): cuts low bits at one
// point at a time and compares every scene with the double precision
// reference. Prints the table in docs/SPEC.md.
#include <cmath>
#include <cstdio>
#include <future>

#include "../../libkvgpu/tests/scenes.h"
#include "../kvmodel.h"

using namespace kvgpu;

namespace {

double psnr(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b)
{
	double sum = 0;
	for(size_t i = 0; i < a.size(); ++i)
		for(int k = 0; k < 24; k += 8)
		{
			const double d = static_cast<double>((a[i] >> k) & 255) - static_cast<double>((b[i] >> k) & 255);
			sum += d * d;
		}
	return sum == 0 ? 99 : 10 * std::log10(255.0 * 255.0 * 3 * static_cast<double>(a.size()) / sum);
}

std::vector<uint32_t> render(const char* backend, int scene)
{
	std::vector<uint32_t> picture;
	std::unique_ptr<Backend> b = create_backend(backend, 64u << 20);
	render_scene(*b, scene, 1280, 720, picture);
	return picture;
}

struct Point { int id; const char* name; int bits; int tried[4]; };
const Point kPoints[] = {
	{ kv::kCutWeight, "1/w ağırlıkları", 24, { 12, 16, 18, 24 } },
	{ kv::kCutFine, "Konum ve doku ara değer katsayısı", 24, { 16, 18, 20, 24 } },
	{ kv::kCutCoarse, "Renk, normal, sis ara değer katsayısı", 17, { 10, 12, 14, 17 } },
	{ kv::kCutLight, "Işık vektörü ve normal bileşeni", 18, { 12, 14, 16, 18 } },
	{ kv::kCutColor, "Renk, noktadan sonraki bit", 12, { 8, 9, 10, 12 } },
};

} // namespace

int main()
{
	std::vector<std::future<std::vector<uint32_t>>> jobs;
	std::vector<std::vector<uint32_t>> reference;
	for(int s = 0; s < kSceneCount; ++s) jobs.push_back(std::async(std::launch::async, render, "ref", s));
	for(auto& j : jobs) reference.push_back(j.get());
	printf("| Ara değer | Bit |");
	for(int s = 0; s < kSceneCount; ++s) printf(" %s |", kScenes[s].name);
	printf(" en düşük |\n|---|---:|");
	for(int s = 0; s <= kSceneCount; ++s) printf("---:|");
	printf("\n");
	for(const Point& p : kPoints)
		for(int bits : p.tried)
		{
			kv::precision_drop[p.id] = p.bits - bits;
			jobs.clear();
			for(int s = 0; s < kSceneCount; ++s) jobs.push_back(std::async(std::launch::async, render, "model", s));
			double lowest = 99;
			printf("| %s | %s%d%s |", p.name, bits == p.bits ? "**" : "", bits, bits == p.bits ? "**" : "");
			for(int s = 0; s < kSceneCount; ++s)
			{
				const double q = psnr(jobs[static_cast<size_t>(s)].get(), reference[static_cast<size_t>(s)]);
				lowest = std::fmin(lowest, q);
				printf(" %.1f |", q);
			}
			printf(" %.1f |\n", lowest);
			kv::precision_drop[p.id] = 0;
		}
	return 0;
}
