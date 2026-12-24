// 야문 파일 정리기 - 압축 파일의 속 목록 읽기 (플랫폼 독립)
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct ArcEntry { std::string name; uint64_t size = 0; uint32_t crc = 0; bool dir = false, utf8 = false; };
struct ArcReader { uint64_t size = 0; std::function<bool(uint64_t off, void* buf, size_t n)> read; };

// 읽을 수 없는 형식·암호로 잠긴 목록·나눈 압축이면 false
bool ArcList(ArcReader& r, std::vector<ArcEntry>& es);
