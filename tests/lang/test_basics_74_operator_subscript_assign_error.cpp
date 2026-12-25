// =============================================================================
// 测试（错误用例）：operator[] 返回值类型不能作为赋值目标
// =============================================================================
// 理论点：
//   · [expr.sub]/[over.sub]：`v[i] = x` 写回要求 operator[] 返回左值引用；
//     返回值类型得到临时值，赋值给临时值非法（clang: expression is not assignable）。
// 预期行为：rc=1，诊断文案与 clang++-18 对齐
//   clang:  error: expression is not assignable
//   minicc: [ERROR] [Semantic Error] ...: expression is not assignable
// 对照 clang：clang++-18 -std=c++20 -fsyntax-only 同样失败。
// =============================================================================

struct V {
    int data[2];

    int operator[](int i) {
        return data[i];
    }
};

int main() {
    V v;
    v.data[0] = 1;
    v[0] = 5;
    return 0;
}
