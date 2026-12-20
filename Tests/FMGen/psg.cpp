// Optional fmgen PSG start-up and save/restore. Copyright (c) 2026 shunnag. MIT.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <new>
#include <sound/fmgen/fmgen_psg.h>

namespace {
using Audio = std::array<int32, 4096>;
struct Chip {
	explicit Chip(unsigned fill) {
		std::memset(storage, fill, sizeof(storage));
		psg = new (storage) PSG;
		psg->SetClock(1996800, 44100);
		psg->SetVolume(0);
		psg->Reset();
	}
	~Chip() { psg->~PSG(); }
	Chip(const Chip &) = delete;
	Chip &operator=(const Chip &) = delete;
	Audio render() {
		Audio out{};
		psg->Mix(out.data(), int(out.size() / 2));
		return out;
	}
	alignas(PSG) unsigned char storage[sizeof(PSG)];
	PSG *psg;
};

Audio chord(int fill, int shape, bool &restored) {
	Chip first(fill);
	for (unsigned c = 0; c < 3; ++c) {
		first.psg->SetReg(c * 2, 130 + 32 * c);
		first.psg->SetReg(c * 2 + 1, 1);
		first.psg->SetReg(8 + c, c == 0 ? 16 : 14 - c);
	}
	first.psg->SetReg(6, 11);
	first.psg->SetReg(7, 0x28);
	first.psg->SetReg(11, 13);
	first.psg->SetReg(12, 0);
	first.psg->SetReg(13, shape);
	const auto start = first.render();
	PSGData data{};
	first.psg->DataSave(&data);
	const auto next = first.render();
	Chip second(fill);
	second.psg->DataLoad(&data);
	restored &= next == second.render();
	return start;
}
}

int main() {
	unsigned initial = 0, resumed = 0;
	for (int shape = 0; shape < 16; ++shape) {
		bool restored = true;
		const auto reference = chord(0, shape, restored);
		if (*std::max_element(reference.begin(), reference.end()) <= 0) return 2;
		for (unsigned fill : {0x2a, 0x55, 0xab, 0xff}) {
			if (chord(fill, shape, restored) != reference) ++initial;
		}
		if (!restored) ++resumed;
	}
	std::printf("PSG startup differences: %u/64, envelope restore differences: %u/16\n", initial, resumed);
	return initial || resumed;
}
