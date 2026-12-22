// =============================================================================
// 测试（错误用例）：内置 std 层的短名不外溢到别的命名空间
// =============================================================================
// 理论点：
//   · [basic.lookup.qual]/1：`false_type` 只登记在名字表的 std 层，非 std 的
//     命名空间里裸名查不到（内层遮蔽外层也答不出一个不在外层可见链上的名字）。
//   · 反面教材：若把 shim 的短名直接登记到全局层（或让 ④ 兜底按当前命名空间
//     随意拼键命中），这条会被静默放行（BUGS.md B94，docs/learn/83）。
// 预期行为：rc=1，诊断文案与 clang++-18 逐字一致
//   clang:  error: unknown type name 'false_type'
//   minicc: [ERROR] [Semantic Error] 1:1: unknown type name 'false_type' ...
//   ★ 位置锚点的既有口径差异：本仓 Type 无 location 字段，诊断落在 1:1；
//     文案逐字相同，rc 相同。
// 对照 clang：clang++-18 -std=c++20 同样编译失败（unknown type name 'false_type'）。
// =============================================================================

namespace N {
    false_type x;
}

int main() {
    return 0;
}
