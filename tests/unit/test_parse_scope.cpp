// =============================================================================
// 单测：解析期活作用域表（ParseScopeTable）—— clang Scope 链的对应物
// =============================================================================
// 考察不变量（不钉具体容器/日志，命名规则随便改都不会误报）：
//   · 链：进出作用域，名字进它所在的那一层；
//   · 遮蔽：内层同名遮蔽外层（首命中即返回）；
//   · 可见性：命名空间里的类型在命名空间外【不可见】（裸名查不到）；
//   · 限定名：限定者逐段定位，末段只在限定者那层查（不外溢到全局）；
//   · 逐段绑定：同名两段（"Ns::Ns::A"）靠【路径】区分，不靠名字 ——
//     第 1 段是无限定查找（内→外首命中即止），后续段被限定在上一段那层；
//   · 持久：离开命名空间/类之后，`N::T` 仍要查得到（clang 的 DeclContext 持久）；
//   · 透明：模板形参作用域对【名字登记】透明（模板名属外层，形参名属形参域）；
//   · 局部：函数/块里的局部类不持久（`f::Local` 不是合法限定名）。
// ★ 与 NameRegistry 的分水岭（判据级）：NameRegistry 对裸名"跨作用域 OR"，
//   本表"沿链首命中即返回" —— 同一段源码，前者说"可见"、后者说"不可见"。
// =============================================================================

#include "parse_scope.h"

#include "ast.h"

#include <gtest/gtest.h>

using namespace minicc;

namespace {

// ── 链与遮蔽 ────────────────────────────────────────────────────────────────

TEST(ParseScopeChain, DeclaredNameIsFoundInItsOwnScope) {
    ParseScopeTable t;
    t.declare("S", ScopeBit::Type);
    EXPECT_EQ(t.classify("S"), ScopeBit::Type);
    EXPECT_TRUE(t.isDeclared("S"));
    EXPECT_EQ(t.classify("Unknown"), 0u);
    EXPECT_FALSE(t.isDeclared("Unknown"));
}

TEST(ParseScopeChain, InnerScopeShadowsOuter) {
    ParseScopeTable t;
    t.declare("x", ScopeBit::Value);            // 全局 x
    t.openScope(ScopeKind::Function, "f", ScopeBit::Value);
    t.declare("x", ScopeBit::Type);             // 函数里的 x（同名不同类）
    // ★ 内层遮蔽外层：查到的应是内层那一位（类型位），不是两层并集。
    EXPECT_EQ(t.classify("x"), ScopeBit::Type);
    t.leave();
    EXPECT_EQ(t.classify("x"), ScopeBit::Value); // 出了函数作用域，外层那份回来
}

TEST(ParseScopeChain, NamespaceMemberIsNotVisibleOutside) {
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    t.declare("S", ScopeBit::Type);
    EXPECT_EQ(t.classify("S"), ScopeBit::Type);  // 在 N 里面：可见
    t.leave();
    // ★ 出了 N 就不该查到 —— 这正是 NameRegistry 判错的地方（跨作用域 OR）。
    EXPECT_EQ(t.classify("S"), 0u);
}

TEST(ParseScopeChain, DepthAndPathGrowWithNesting) {
    ParseScopeTable t;
    EXPECT_EQ(t.depth(), 1u);
    EXPECT_EQ(t.currentPath(), "");
    t.openScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    EXPECT_EQ(t.currentPath(), "N::");
    t.openScope(ScopeKind::Class, "C", ScopeBit::Type);
    EXPECT_EQ(t.currentPath(), "N::C::");
    t.openScope(ScopeKind::Block, "", 0u);
    EXPECT_EQ(t.currentPath(), "N::C::");   // 块不引入路径成分
    t.leave();
    t.leave();
    t.leave();
    EXPECT_EQ(t.currentPath(), "");
}

// ── 限定名 ──────────────────────────────────────────────────────────────────

TEST(ParseScopeQualified, LooksUpInsideTheQualifierOnly) {
    ParseScopeTable t;
    t.declare("B", ScopeBit::Type);                  // 全局 B
    t.openScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    t.declare("S", ScopeBit::Type);                  // N::S
    t.leave();
    // N 里没有 B ⇒ 查不到，【不外溢】到全局 B（B38「由宽改严」）。
    EXPECT_EQ(t.classifyQualified("N::B"), 0u);
    EXPECT_EQ(t.classifyQualified("N::S"), ScopeBit::Type);
}

TEST(ParseScopeQualified, SurvivesLeavingTheNamespace) {
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    t.declare("S", ScopeBit::Type);
    t.leave();
    // ★ 离开命名空间之后 `N::S` 仍要查得到 —— clang 的 DeclContext 是持久的，
    //   Scope 节点才是临时的（clang/include/clang/Sema/Scope.h:Scope）。
    EXPECT_EQ(t.classifyQualified("N::S"), ScopeBit::Type);
    EXPECT_EQ(t.classify("S"), 0u);   // 但裸名依然不可见（可见性 ≠ 限定可达）
}

TEST(ParseScopeQualified, MultiSegmentQualifier) {
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    t.openScope(ScopeKind::Class, "C", ScopeBit::Type);
    t.declare("m", ScopeBit::Value);
    t.leave();
    t.leave();
    EXPECT_EQ(t.classifyQualified("N::C::m"), ScopeBit::Value);
    EXPECT_EQ(t.classifyQualified("N::C::nope"), 0u);
}

// ── 类作用域与模板形参作用域 ────────────────────────────────────────────────

TEST(ParseScopeClass, MembersLiveInTheClassScope) {
    ParseScopeTable t;
    t.openScope(ScopeKind::Class, "C", ScopeBit::Type);
    t.declare("f", ScopeBit::Value);
    EXPECT_EQ(t.classify("f"), ScopeBit::Value);
    t.leave();
    // 出了类作用域，成员不再"无限定可见"，但限定名仍可达。
    EXPECT_EQ(t.classify("f"), 0u);
    EXPECT_EQ(t.classifyQualified("C::f"), ScopeBit::Value);
}

TEST(ParseScopeTemplate, ParamScopeIsTransparentForTheTemplateName) {
    ParseScopeTable t;
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type);              // 形参名属形参域
    t.openScope(ScopeKind::Class, "Box", ScopeBit::Type | ScopeBit::Template);
    t.declare("v", ScopeBit::Value);
    t.leave();   // 类作用域
    t.leave();   // 模板形参作用域
    // ★ 模板的名字属于【外层】（命名空间），不属于形参域 —— 这就是"透明"。
    EXPECT_EQ(t.classify("Box"), ScopeBit::Type | ScopeBit::Template);
    // 形参名随形参作用域一起消失。
    EXPECT_EQ(t.classify("T"), 0u);
    EXPECT_EQ(t.classifyQualified("Box::v"), ScopeBit::Value);
}

TEST(ParseScopeTemplate, ParamNameVisibleInsideTheTemplateBody) {
    ParseScopeTable t;
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type);
    t.openScope(ScopeKind::Class, "Box", ScopeBit::Type | ScopeBit::Template);
    // 类体里能看见形参 T。
    EXPECT_EQ(t.classify("T"), ScopeBit::Type);
    t.leave();
    t.leave();
}

// ── 局部类不持久 ────────────────────────────────────────────────────────────

TEST(ParseScopeLocal, LocalClassIsNotPersisted) {
    ParseScopeTable t;
    t.openScope(ScopeKind::Function, "f", ScopeBit::Value);
    t.openScope(ScopeKind::Class, "Local", ScopeBit::Type);
    t.declare("x", ScopeBit::Value);
    t.leave();   // 类作用域
    t.leave();   // 函数作用域
    // ★ 局部类没有 `f::Local` 这种限定名（C++ 里不存在），故不持久化。
    EXPECT_EQ(t.classifyQualified("f::Local::x"), 0u);
    // 但全局作用域里没有 f，也没有 Local。
    EXPECT_EQ(t.classify("Local"), 0u);
}

// ── 位可以并存 ──────────────────────────────────────────────────────────────

TEST(ParseScopeBits, SameNameCanBeBothTypeAndTemplate) {
    ParseScopeTable t;
    t.declare("Box", ScopeBit::Type);
    t.declare("Box", ScopeBit::Template);
    EXPECT_EQ(t.classify("Box"), ScopeBit::Type | ScopeBit::Template);
}

// ─────────────────────────────────────────────────────────────────────────────
// 名字登记表的退场（Stage 3 批 2）：旧表（NameRegistry）是【前向扫 token 流】
// 猜出来的跨作用域并集，本表是 Sema 的活作用域链 —— 下面四条钉住两者的分水岭。
// ─────────────────────────────────────────────────────────────────────────────

TEST(ParseScopeRetirement, TemplateInNamespaceIsNotVisibleAsBareName) {
    // ★ 旧表说"可见"（裸名对任意作用域 OR 取并集）⇒ `B<int>` 在 N 外也被
    //   当成模板；真 C++ 里 N 里的模板在 N 外不可见（[basic.lookup.unqual]）。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "N", ScopeBit::Namespace);
    t.declare("B", ScopeBit::Type | ScopeBit::Template);
    t.leave();
    EXPECT_EQ(t.classify("B"), 0u);              // 裸名不可见
    EXPECT_EQ(t.classifyQualified("N::B"), ScopeBit::Type | ScopeBit::Template);
}

TEST(ParseScopeRetirement, ClassScopeAliasIsNotVisibleOutsideTheClass) {
    // ★ 旧表把类体内的名字登记在【外层】作用域 ⇒ 全局裸用 `B` 被误判成
    //   "这里有类型 B"（basics_27 的现场）；活表里它只活在类作用域内。
    ParseScopeTable t;
    t.openScope(ScopeKind::Class, "A", ScopeBit::Type);
    t.declare("B", ScopeBit::Type);              // A 内的 using B = int;
    t.leave();
    EXPECT_EQ(t.classify("B"), 0u);              // 类外不可见
    EXPECT_EQ(t.classifyQualified("A::B"), ScopeBit::Type);
}

TEST(ParseScopeRetirement, ValueBitDistinguishesShadowingFromTypes) {
    // ★ 旧表没有 value 位 ⇒ 块作用域的变量遮蔽同名全局类型时，Parser 分不出
    //   `S;` 是声明还是表达式（basics_23 现场②）；活表有 value 位 ⇒ 分得出。
    ParseScopeTable t;
    t.declare("S", ScopeBit::Type);              // 全局 struct S
    EXPECT_EQ(t.classify("S") & ScopeBit::Value, 0u);   // 类型：不是值
    t.openScope(ScopeKind::Block, "", 0u);
    t.declare("S", ScopeBit::Value);             // 块作用域的 int S;
    EXPECT_EQ(t.classify("S") & ScopeBit::Value, ScopeBit::Value);
    EXPECT_EQ(t.classify("S") & ScopeBit::Type, 0u);    // ★ 遮蔽：类型位被压住
    t.leave();
    EXPECT_EQ(t.classify("S") & ScopeBit::Value, 0u);   // 出了块作用域，遮蔽消失
}

TEST(ParseScopeRetirement, NamespaceScopeStackIsRestoredOnPop) {
    // 旧表的花括号深度配对只能判"在不在某个作用域"，活表直接给出路径与深度。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "N1", ScopeBit::Namespace);
    t.openScope(ScopeKind::Namespace, "N2", ScopeBit::Namespace);
    t.declare("S2", ScopeBit::Type);
    t.leave();
    t.declare("S1", ScopeBit::Type);             // N1 里的（不在 N2 里）
    t.leave();
    EXPECT_EQ(t.classifyQualified("N1::N2::S2"), ScopeBit::Type);
    EXPECT_EQ(t.classifyQualified("N1::S1"), ScopeBit::Type);
    EXPECT_EQ(t.classifyQualified("N1::N2::S1"), 0u);   // N2 里没有 S1
    EXPECT_EQ(t.classify("S1"), 0u);                     // 裸名都在 N1 之外不可见
}

// ── 限定名逐段绑定：同名两段靠【路径】区分，不靠名字 ─────────────────────────

TEST(ParseScopeChain, RepeatedQualifierSegmentsBindByPath) {
    // ★ 第 1 段是【无限定查找】（内→外，首命中即止）；第 2 段被限定在第 1 段
    //   落到的那【一层】里查（不外溢）⇒ 同一句 "Ns::Ns::A" 在不同位置绑到
    //   不同实体：靠的是路径（身份），不是名字。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "Ns", ScopeBit::Namespace);  // 全局 Ns → "Ns::"
    t.openScope(ScopeKind::Namespace, "Ns", ScopeBit::Namespace);  // Ns 里的 Ns → "Ns::Ns::"
    t.declare("A", ScopeBit::Type);                               // A 在 "Ns::Ns::" 层
    t.leave();                                                    // 出内层 Ns
    // ★ 还在【外层 Ns】里：第 1 段命中栈顶那层登记的【内层 Ns】⇒ 第 2 段落空
    EXPECT_EQ(t.classifyQualified("Ns::Ns::A"), 0u);
    EXPECT_EQ(t.classifyQualified("Ns::A"), ScopeBit::Type);      // 第 1 段绑内层 ⇒ A 在内层
    t.leave();                                                    // 出外层 Ns，回到全局
    // ★ 全局：第 1 段命中【外层 Ns】⇒ 第 2 段在外层里找到内层 ⇒ A 命中
    EXPECT_EQ(t.classifyQualified("Ns::Ns::A"), ScopeBit::Type);
    EXPECT_EQ(t.classifyQualified("Ns::A"), 0u);                  // 外层里没有 A（不外溢到内层）
}

// ── 边界（B55）：同 path 的多层只查最内层 ─────────────────────────────────────

TEST(ParseScopeChain, SamePathLayersResolveToInnermostOnly) {
    // ★ 【边界】不是契约：`lookupInPath` 按 path 认层 ⇒ 同 path 的多层只查最内层。
    //   函数作用域与其内部的块作用域共用路径 "f::"（Block 不加路径成分）
    //   ⇒ 块作用域开着时，"f::" 的查询只看块作用域，函数作用域那份被跳过。
    // ★ 将来若让块作用域参与路径、或支持 `f::x` 形态的限定名，这里要改成
    //   "同 path 的各层合并查"（BUGS.md B55）。
    ParseScopeTable t;
    t.openScope(ScopeKind::Function, "f", ScopeBit::Value);      // path "f::"
    t.declare("x", ScopeBit::Value);                              // x 登记在函数作用域
    EXPECT_EQ(t.classifyQualified("f::x"), ScopeBit::Value);      // 块未开：命中
    t.openScope(ScopeKind::Block, "", 0u);                        // 块作用域 path 也是 "f::"
    EXPECT_EQ(t.classifyQualified("f::x"), 0u);                    // 块已开：同 path 只查最内层 ⇒ 落空
    t.leave();
    EXPECT_EQ(t.classifyQualified("f::x"), ScopeBit::Value);      // 块关了：又回来
}

// ── canonical：相对写法 → 登记名（classifyQualified 的"给答案版"）──────────────
// ★ 与 classifyQualified 的区别：那个只回答"它是什么"（种类位），这个回答
//   "它的全名怎么写"（登记名）。四个域（类型名 / 限定者 / 基类名 / 表达式）
//   共用它，所以每条判据都单独钉一遍。

TEST(ParseScopeCanonical, DoubleColonIsSplitAsOneSeparator) {
    // ★ 切段按【整对】"::"：单个 ':' 不切。早期实现逐个 ':' 切，`b::C` 被切成
    //   ["b","","C"]，中间那个空段当限定者去查，必然落空 ⇒ 合法写法被拒收。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "b", ScopeBit::Namespace);
    t.declare("C", ScopeBit::Type);                            // b::C
    t.leave();
    t.openScope(ScopeKind::Class, "D", ScopeBit::Type);        // 全局 D
    t.leave();
    EXPECT_EQ(t.canonical("b::C", "D"), "b::C");
}

TEST(ParseScopeCanonical, FirstSegmentIsSearchedOutward) {
    // [basic.lookup.unqual]/7：首段由内向外 —— `a::b` 内写 `b::C`，b 是 a 的成员，
    // 答案 a::b::C 落在【再外一层】，只试当前那一档会得到 a::b::b::C（不存在）。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "a", ScopeBit::Namespace);
    t.openScope(ScopeKind::Namespace, "b", ScopeBit::Namespace);
    t.declare("C", ScopeBit::Type);                            // a::b::C
    t.leave();                                                 // 出 b
    t.openScope(ScopeKind::Class, "D", ScopeBit::Type);        // a::D
    t.leave();                                                 // 出 D ⇒ 停在 a::
    EXPECT_EQ(t.canonical("b::C", "a::D"), "a::b::C");         // 起点是类
    EXPECT_EQ(t.canonical("b::C", "a"), "a::b::C");            // 起点是命名空间
}

TEST(ParseScopeCanonical, InnerScopeShadowsOuterForFirstSegment) {
    // ★ 首段"首命中即停"：内层同名命名空间遮蔽外层同名的那一个。
    //   Ns::Ns::A 里第一段命中内层 Ns ⇒ A 只看内层那层（外层有 A 也不算）。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "Ns", ScopeBit::Namespace);   // 全局 Ns
    t.openScope(ScopeKind::Namespace, "Ns", ScopeBit::Namespace);   // Ns 里的 Ns
    t.declare("A", ScopeBit::Type);                                // 内层有 A
    t.leave();
    t.declare("A", ScopeBit::Type);                                // 外层也有 A
    t.leave();
    EXPECT_EQ(t.canonical("Ns::A", "Ns"), "Ns::Ns::A");            // 起点内层 ⇒ 内层 A
    EXPECT_EQ(t.canonical("Ns::A", ""), "Ns::A");                  // 起点全局 ⇒ 外层 A
}

TEST(ParseScopeCanonical, LaterSegmentsDoNotOverflow) {
    // [basic.lookup.qual]/1：后续段只在前一段落到的那层里查，查不到就是没有
    // （不许退到外层或全局找同名的）—— 否则会拼出一个"看起来对"的幻影名字。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "a", ScopeBit::Namespace);
    t.openScope(ScopeKind::Namespace, "b", ScopeBit::Namespace);
    t.leave();
    t.leave();
    t.declare("C", ScopeBit::Type);                            // 全局 C（不在 a::b 里）
    EXPECT_EQ(t.canonical("b::C", "a"), "");                   // 不外溢到全局 C
    EXPECT_EQ(t.canonical("b::NoSuch", "a"), "");              // 也不许拼出 a::b::NoSuch
}

TEST(ParseScopeCanonical, LeadingGlobalQualifierOnlyLooksAtGlobal) {
    // 前导 "::" = 全局限定：起点层链压成全局一层，当前位置不再参与。
    // ★ 对照：同样的写法去掉前导 "::"，首段会命中【近处】的 holder::ns（遮蔽），
    //   那层里没有 B（且不外溢）⇒ 换不出来。两条一起才说明"起点真的被压成全局"。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "ns", ScopeBit::Namespace);
    t.declare("B", ScopeBit::Type);                            // 全局 ns::B
    t.leave();
    t.openScope(ScopeKind::Namespace, "holder", ScopeBit::Namespace);
    t.openScope(ScopeKind::Namespace, "ns", ScopeBit::Namespace);
    t.declare("D", ScopeBit::Type);                            // holder::ns::D（没有 B）
    t.leave();
    t.leave();
    EXPECT_EQ(t.canonical("::ns::B", "holder"), "ns::B");      // 全局限定 ⇒ 全局 ns::B
    EXPECT_EQ(t.canonical("ns::B", "holder"), "");             // 无前导 ⇒ 内层 ns 遮蔽 ⇒ 换不出来
}

TEST(ParseScopeCanonical, MissingNameYieldsEmptyNotFabricatedName) {
    // 存在性守卫：末段在最终那层里必须先存在，否则返回空串让调用方原样保留
    // 源码拼写（诊断要说用户写的名字，见 docs/learn/68 的 m3 教训）。
    ParseScopeTable t;
    t.openScope(ScopeKind::Namespace, "ns", ScopeBit::Namespace);
    t.leave();
    EXPECT_EQ(t.canonical("ns::NoSuch", ""), "");
    EXPECT_EQ(t.canonical("NoSuch::X", ""), "");
    EXPECT_EQ(t.canonical("NoSuch", ""), "");
}

// ── 模板形参负载：形参名与形参节点登记在同一层作用域（学习文档：模板形参可见性）────────

TEST(ParseScopeTemplateParam, DeclaredParamIsFoundInItsScopeLayer) {
    ParseScopeTable t;
    TemplateParam tp;
    tp.name = "T";
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type, &tp);
    EXPECT_EQ(t.lookupTemplateParam("T"), &tp);
    EXPECT_EQ(t.classify("T"), ScopeBit::Type);
    t.leave();
    // 形参层不持久化：离开模板声明后既不可见也查不到形参节点。
    EXPECT_EQ(t.lookupTemplateParam("T"), nullptr);
    EXPECT_EQ(t.classify("T"), 0u);
}

TEST(ParseScopeTemplateParam, InnerParamShadowsOuterAndReturns) {
    ParseScopeTable t;
    TemplateParam outer;
    outer.name = "T";
    TemplateParam inner;
    inner.name = "T";
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type, &outer);
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type, &inner);
    EXPECT_EQ(t.lookupTemplateParam("T"), &inner);   // 内层遮蔽外层
    t.leave();
    EXPECT_EQ(t.lookupTemplateParam("T"), &outer);   // 出内层，外层回来
    t.leave();
    EXPECT_EQ(t.lookupTemplateParam("T"), nullptr);
}

TEST(ParseScopeTemplateParam, ParamKindsShareOneChain) {
    // 类型形参、NTTP、模板模板形参都在同一条作用域链上，种类位不同、节点各是各的。
    ParseScopeTable t;
    TemplateParam ty;
    ty.name = "T";
    ty.kind = TemplateParamKind::Type;
    TemplateParam nt;
    nt.name = "N";
    nt.kind = TemplateParamKind::NonType;
    TemplateParam tt;
    tt.name = "C";
    tt.kind = TemplateParamKind::Template;
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type, &ty);
    t.declare("N", ScopeBit::Value, &nt);
    t.declare("C", ScopeBit::Template, &tt);
    EXPECT_EQ(t.lookupTemplateParam("T"), &ty);
    EXPECT_EQ(t.lookupTemplateParam("N"), &nt);
    EXPECT_EQ(t.lookupTemplateParam("C"), &tt);
    EXPECT_EQ(t.lookupTemplateParam("NoSuch"), nullptr);
    t.leave();
}

TEST(ParseScopeTemplateParam, OrdinaryDeclarationShadowsOuterParam) {
    // 内层普通声明同名 ⇒ 遮蔽外层模板形参（[basic.scope.scope]）。
    ParseScopeTable t;
    TemplateParam tp;
    tp.name = "T";
    t.openScope(ScopeKind::TemplateParam, "", 0u);
    t.declare("T", ScopeBit::Type, &tp);
    t.openScope(ScopeKind::Class, "Box", ScopeBit::Type);
    t.declare("T", ScopeBit::Value);                 // 类里有个成员叫 T
    EXPECT_EQ(t.classify("T"), ScopeBit::Value);
    EXPECT_EQ(t.lookupTemplateParam("T"), nullptr);  // 被内层普通声明挡住
    t.leave();
    EXPECT_EQ(t.lookupTemplateParam("T"), &tp);      // 出了类作用域，形参回来
    t.leave();
}

}  // namespace
