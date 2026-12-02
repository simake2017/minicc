// =============================================================================
// 测试：访问控制（ROADMAP §0.1 批 0-13；BUGS.md B67）
// =============================================================================
// 理论点：
//   · [class.access]/1：`class` 的默认访问级别是 private，`struct` 是 public；
//     public 成员谁都能取，private 只有【同一个类的成员】能取。
//   · [class.protected]/1：派生类的成员可以访问基类的 protected 成员。
//   · [class.access.nest]/1（C++11 起）：嵌套类对 enclosing 类的成员享有同等访问权。
//   · ★ 判据落点：访问控制是【使用点】的判据。clang 把它放在
//     SemaAccess::CheckAccess（clang/lib/Sema/SemaAccess.cpp），由取成员的表达式
//     在**决议之后**调用；成员挂进 DeclContext（定义登记）时从不看 access。
//     本实现同款：`SemanticAnalyzer::checkMemberAccess` 是唯一判据，
//     `m_symbolTable` 里 private 成员的符号照样在（这一点由单测第 ⑧ 例钉住）。
// 预期行为：rc=0，且每个检查点用不同的返回值定位失败处 ——
//   合法形态全过；非法形态见 test_basics_41_access_control_error.cpp（rc=1）。
// 对照 clang：clang++-18 -std=c++20 同样 rc=0。
// =============================================================================

// ── GoogleTest 入口（仅 CLion 单用例 Run/Debug；minicc 编译时本块被条件编译抹掉）──
#ifdef MINICC_GTEST_TEST
#include <gtest/gtest.h>
#define main minicc_gtest_body
static int minicc_gtest_body();
TEST(Integration, test_basics_40_access_control) { minicc_gtest_body(); }
#endif

// ── ① class 的私有字段：类内可取，public 方法作为唯一出口 ──
class Priv {
    int v;
    static int s;
public:
    Priv() { v = 3; s = 4; }
    int get() { return v; }
    int stat() { return s; }
    int peek() const { return v; }
    int viaThis() { return this->v + this->s; }   // ★ 经 this 取自己的 private ⇒ 放行
};
int Priv::s = 0;

// ── ② protected：派生类成员经 this-> 取基类 protected 成员 ──
// ★ 这里刻意用 protected 的【成员函数】而不是数据成员：基类字段的读取另有
//   已知缺陷（合成默认构造不调基类构造 ⇒ 读到 0，BUGS.md B68），与本判据无关。
struct Base {
protected:
    int pf() { return 5; }
};

struct Derived : Base {
    int use() { return this->pf(); }     // 派生类成员 ⇒ 放行
};

// ── ③ 嵌套类访问 enclosing 类的 private（[class.access.nest]/1）──
// ★ 用【引用形参】而不是指针成员：`p->field`（指针取字段）是本项目的既有缺口
//   （BUGS.md B50 同族），与本判据无关，别让它把用例染红。
class Enclosing {
    int secret;
public:
    Enclosing() { secret = 6; }
    struct Inner {
        int peek(Enclosing& e) { return e.secret; }
    };
};

// ── ④ struct 的默认访问级别是 public ──
struct Open {
    int w;
};

int main() {
    Priv a;
    if (a.get() != 3) return 11;

    // 类外的 static 访问：s 是 private，但 stat() 是 public 出口
    if (a.stat() != 4) return 12;

    Derived d;
    if (d.use() != 5) return 13;          // protected 走派生类成员

    Enclosing e;
    Enclosing::Inner i;
    if (i.peek(e) != 6) return 14;        // 嵌套类取 enclosing 的 private

    Open o;
    o.w = 7;                              // struct 默认 public
    if (o.w != 7) return 15;

    const Priv cp;
    if (cp.peek() != 3) return 16;        // const 对象的 const 成员函数

    if (a.viaThis() != 7) return 17;      // this->v + this->s = 3 + 4

    return 0;
}
