// 야문 파일 정리기 - 문서에서 본문 글만 꺼내기
#pragma once
#include <string>
// ext: docx hwpx odt hwp pdf (소문자). 암호 문서, 글이 없는 PDF(스캔본), 글자를 제대로 읽을 수 없는 문서면 false
bool DocText(const std::string& bytes, const std::string& ext, std::u32string& out);
