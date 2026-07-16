// バイナリ直列化ヘルパ（セーブステート用）。docs/19 参照。
#pragma once
#include <istream>
#include <ostream>

namespace nes {

// trivially copyable な値をそのままバイト列として書く / 読む。
// 対称に使うことで「書いた順に読めば必ず元に戻る」を保証する。
template <typename T>
void wr_pod(std::ostream& s, const T& v) {
    s.write(reinterpret_cast<const char*>(&v), sizeof(T));
}
template <typename T>
void rd_pod(std::istream& s, T& v) {
    s.read(reinterpret_cast<char*>(&v), sizeof(T));
}

}  // namespace nes
