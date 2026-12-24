// stl_tool in.stl [out.ply]: prints verdict and counts
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include "../src/core/fast_stl.hpp"
int main(int c, char** v) {
    std::ifstream f(v[1], std::ios::binary | std::ios::ate); std::vector<uint8_t> d(size_t(f.tellg())); f.seekg(0); f.read((char*)d.data(), long(d.size()));
    core::IndexedMesh m; auto t = std::chrono::steady_clock::now(); auto r = core::ReadBinaryStl(d.data(), d.size(), m);
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    const char* n[] = {"Ok", "NotBinary", "BadNumber", "Degenerate", "NonManifold", "Crack", "SmallHole"};
    std::cout << n[int(r)] << " v=" << m.points.size() / 3 << " t=" << m.corners.size() / 3 << " " << s << "s\n";
    if (r == core::StlVerdict::Ok && c > 2) { std::ofstream o(v[2], std::ios::binary); auto h = core::PlyHeader(m); auto p = core::PlyFaces(m); o << h; o.write((char*)m.points.data(), long(m.points.size() * 4)); o.write((char*)p.data(), long(p.size())); }
}
