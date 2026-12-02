// =============================================================================
// tests/lang/test_basics_44_access_control_template_error.cpp
// 访问控制 × 模板实例化：实例化后的成员必须保留【声明时的访问级别】
// =============================================================================
// 预期行为：
//   minicc 拒收，rc=1，文案 `'priv' is a private member of 'Box_int'`
//   （minicc 一律用实例改名口径 `Box_int`，见 learn/13、learn/49）；
//   clang++-18 同样拒收，文案 `'priv' is a private member of 'Box<int>'`。
//
// 考察理论点：
//   · [class.access]/1：访问级别是**声明**的属性。实例化是"照声明造一个类"，
//     造出来的类里成员还是原来的访问级别 —— 克隆不能把 private 洗成 public。
//   · 对照 clang：SemaTemplateInstantiateDecl 克隆 FunctionDecl / FieldDecl 时
//     用 DeclAccessPair 把 access 与声明捆在一起带过去（lib/AST/DeclAccessPair.h），
//     本项目对应 template_instantiation.cpp 的 cloneMethod / 两处 static 克隆。
//   · ★ 本文件是突变 m9（"克隆体不带 access"）在【集成侧】的唯一证据：
//     摘掉那行传递 ⇒ 本文件变成 rc=0（静默放行可见）。
// =============================================================================

template <class T>
class Box {
    T   v;
    int priv() { return 1; }
public:
    Box() { v = 0; }
    int pub() { return 2; }
};

int main() {
    Box<int> b;
    return b.priv();
}
