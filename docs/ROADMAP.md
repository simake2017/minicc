# 后续计划（ROADMAP）

> 状态快照（2026-11-02）：P0 主线（函数模板推导 S1~S6、预处理器）+ 主线 A（构造/析构）
> + 主线 B（自研链接器）+ 主线 G（多继承布局，见 learn/17）已完成。
> 回归红线 test_tmpl_01..10 全绿；mi_03 为登记的既有失败（见主线 G 待办表）；
> **mi_04 已不再失败**（2026-10-08：B20 缺陷 b 修好后菱形 rc=0，与 clang 一致 ——
> 非虚继承的菱形在标准下合法；该文件已改写为私有继承错误用例）。
> 构建：`cmake -S . -B build-linux -DCMAKE_CXX_COMPILER=clang++-18 && cmake --build build-linux -j`
>
> ★ **2026-11-20**：§0.1 批 0-6（**嵌套类的构造/析构身份 + 初始化列表构造目标**，BUGS.md B60
> ＝ 用户点单，不是按序挑的）已完成（docs/learn/62 + BUGS.md B60，连带登记 B61 边界）
> ⇒ **下一批仍是批 0-3（B50 全局类对象，★ 段错误）**，之后按 §0.2 进主线 K 六项。
> ★ 本批修的是**合法程序汇编期就炸**（`as` 报 junk）+ 两处静默（成员名泄漏成全局可见 /
> 初始化列表构造符号在调用点重算）。教训：**"登记名"与"函数名"是两个用途** ——
> 构造函数恰好是同一个字符串被两用的地方，最容易混。
>
> ★ **2026-11-12**：登记 §0.1 **批 0-6 / 0-7 / 0-8 / 0-9 / 0-10**（类外定义的限定者判据整条链 B60 /
> 类模板静态成员的类外定义 B61 / 类体 static 成员解析日志 use-after-move B62 /
> Sema `stack@` 与 CodeGen 槽位不同源 B63 / `const T&` 的两种表示 B64）。
> ★ **编号说明**：B59 已被同日的「模板限定表达式丢失多级链」占用（✅ 已修，learn/60），
> 本批四条顺延为 B60~B63；后续 0-10 继续用 B64。
> ★ **执行序：0-3（B50，★ 段错误）→ 0-6 → 0-7 → 0-8 → 0-9 → 0-10**；
> 0-6 是"静默接受非法程序 + 合法程序走错实体"，排在段错误之后、主线 K 之前；
> 0-10 与 0-6 同族（判据/表示两处各算），宜与 B6/B58 的引用线一起收口。
>
> ★ **2026-11-11**：§0.1 批 0-5（**引用的别名语义**，BUGS.md B6）已完成
> （docs/learn/59 + BUGS.md B6；连带登记 B58 边界）
> ⇒ **下一批仍是批 0-3（B50 全局类对象，★ 段错误）**，之后 **0-6 → 0-7 → 0-8 → 0-9**，再按 §0.2 进主线 K 六项。
> ★ 本批修的是**静默算错**（引用变量的写回不到被引用对象；引用形参实参按值传）——
> 两处同款，靠判据单点（`isAliasBinding`）统一。
> ★ **教训两条**：① "文档里写着这条路是对的"不等于它真的对 ——
> B6 台账原文"引用形参天生正确"被**实测**推翻；② "作用域"不是一张表，是一条链
> —— 别名表第一版用平表，自测当场 SIGSEGV（同名变量跨块遮蔽）。
>
> ★ **2026-11-10**：§0.1 批 0-4（**成员模板的形参表收口到自由模板那一份**）已完成
> （docs/learn/58 + BUGS.md B56；连带登记 B57 推导侧两处缺口）
> ★ 本批是"两处各写一遍"的收口（不是新特性）：形参表现在**只有一份实现**
> （`parseTemplateParameterList`），成员模板与自由模板形态与能力完全一致。
> ★ 副作用：主线 K 的 K-4（模板模板形参）现在**只需改自由侧那一处**，成员侧自动跟随。
>
> ★ **2026-11-02 重排**：本文件原来按"批次先后"排列（旧的在前面），
> 下个会话读到顶只看到一堆 ✅ 的已完成主线，看不出**下一批该做什么**。
> 现改为：**§0 当前优先级（执行序）→ §1 下一条主线 → §2 既有主线现状（存档）**。
> 重排只动**顺序与优先级**，不删任何历史内容（判据⑤ 资产）。

---

## 0. 当前优先级（下一批起按此顺序）★ 2026-11-02 重排

**一句话**：**理论密度优先** —— 先补「标准有明确条文、clang 有现成答案、且能讲清楚为什么」
的语义；语法面欠账整体降级到 §0.5；**暂不开新战线**（§0.6 明写，免得下个会话顺手加功能）。

★ **2026-11-20 定向**：学习目标从"模板机制"扩到"**C++ 原理 + 布局原理**" ⇒
模板线（§0.4 主线 K）降为收尾，新增 **§0.2 主线 L（对象模型与布局，四批 + 1 可选）**。
执行序：**§0.1 批 0（缺陷收口，B50 段错误最先）→ §0.2 主线 L（L1→L4）∩ §0.3 主线 M（M0 ✅ learn/87 → M1→M5，M0 运算符重载已完成）→ §0.4 主线 K（K-2/K-3 优先）**。
★ **2026-11-20 第二次定向**：学习目标再扩一项 —— **还原 STL 主要数据结构、让 minicc 编得过 ministl**（见 §0.3 主线 M）。L 与 M 是两面：L 讲"布局的规则"，M 看"规则在真实代码里长什么样"。
★ 判据不变：**静默**类缺陷永远排特性前面；"能对拍 clang"优先于"功能更多"。

**排序判据**（两条，缺一不可）：

1. **缺陷优先于特性**：严重度按
   `静默算错` > `静默不匹配` > `诊断不对（clang 也拒，只是文案不同）` > `功能缺失（clang 接受、minicc 拒）`
   —— 与 `docs/BUGS.md` 的 severity 口径一致。
   ★ 前两档之所以最重：**"静默"意味着没有症状**，不会被任何测试、任何日志、
   任何用户报告抓到（B27 / B34 / B46 三次都是这样溜过去的）。
   ★ 第三档与第四档的次序是成本序：改文案不动语义，比补一整条特性便宜一个数量级。
2. **理论密度**：能点名标准章节 + clang 源码对照点 ⇒ 值得单独成批；
   纯"多一个语法糖" ⇒ 降级。

### 0.1 批 0：缺陷与边界收口（成本低，先做）

| # | 项 | 性质 | 现状（clang++-18 对拍，2026-11-02） | 落点 | 验收 |
|---|---|---|---|---|---|
| 0-1 ✅ | **按值返回 + 拷贝省略**（主线 A 延伸） | ★ **静默算错** | `S f(){S s; s.v=7; return s;} S x=f();` ⇒ clang rc=**7** / minicc rc=**0**（初始化式被丢弃，对象退化成默认构造） | sret 风格返回缓冲 + 逐字节拷贝；`visit(VarDeclStmt)` 的平凡拷贝分支补"调用表达式返回类对象"形态 | ✅ **已完成 2026-11-03**：rc=7 与 clang 对拍；**sret 形态**（定义点 spill 隐藏指针 + 返回路径逐字节拷贝 / 调用点 rdi 装缓冲 + 实参右移 / 成员 this 让到 rsi / 虚调用同款）+ **拷贝省略**（缓冲 = 变量槽）；判据单点（"返回类型是不是类"，三处同源）；ctest 403 → **413**；集成新增 1 份、**有意漂移 43 份**（B48 的 push/pop 两行 + 连带的 `.text` 尺寸/`main @` 地址位移；**rc 与运行输出逐字节不变**）；docs/learn/57 + BUGS.md B48/B49 |
| 0-2 ✅ | **实例化步骤 5.8：克隆嵌套类**（批 4 留的边界） | 边界收口 | `template<class T> struct Box{ struct Inner{T v;}; }; Box<int>::Inner i;` ⇒ clang rc=0 / 修前 minicc rc=1 `no type named 'Inner' in 'Box_int'` | `instantiateClassTemplate` 增步骤 5.8：蓝图嵌套类克隆进实例（字段/方法随形参替换），登记名 `Box_int::Inner` | ✅ **已完成 2026-11-03**：rc=0 与 clang 对拍；ctest 396 → **403**；167 份集成日志逐字节零漂移；docs/learn/56 + BUGS.md B47 |
| 0-3 ✅ | **全局类对象**：存储尺寸 + 地址约定（BUGS.md B50） | ★ **段错误 / 静默踩内存** | 修前全局字段读写、按值返回、按引用返回三形态均 SIGSEGV | 按完整 `classLayout.totalSize` 发射零存储；全局类表达式取地址，标量/指针仍加载值 | ✅ **已完成 2026-12-07**：三形态与 clang 对拍 rc=37/43/47；6 单测；双侧突变 2/2（尺寸退化运行 102、地址退化 SIGSEGV）；ctest **524/524**，集成 **197** 份，既有 194 份归一化临时输出路径后零漂移；docs/learn/72。边界：全局动态构造/析构、显式初始化式、全局引用变量另做 |
| 0-4 ✅ | **成员模板的形参表收口到自由模板那一份** | 规则分叉（合法程序被拒 + 5 项能力缺失） | `template <class T> typename T::type get(T x)` ⇒ clang rc=**5** / 修前 minicc rc=1 `unknown type name 'T::type'`（成员侧另写的形参表没同步帧计数 ⇒ **自己**的形参在方法体里认不出） | 抽 `Parser::parseTemplateParameterList` 为唯一实现（自由 + 成员共用）；连带补齐成员侧 无名形参 / 模板模板形参 / 默认实参 / 默认实参约束 | ✅ **已完成 2026-11-10**：rc=5 与 clang 对拍；集成 tests/tmpl/test_tmpl_78（rc=22）+ 单测 `MemberTemplateParams.*` 6 例；突变验证 5/5；**有意漂移 4 份**（rc/输出/汇编逐字节不变），另 165 份零漂移；docs/learn/58 + BUGS.md B56/B57 |
| 0-5 ✅ | **引用的别名语义**（BUGS.md B6） | ★ **静默算错** | `int a=5; int& r=a; r=30;` ⇒ clang rc=**30** / 修前 minicc rc=**5**（引用槽里放的是值的拷贝）；`void f(int& x)` 实参**按值传** ⇒ 同款静默算错（★ 台账原文"形参天生正确"是错的，实测推翻） | 判据单点 `isAliasBinding(type, operandHasAddress)`：局部引用变量绑定到初始化式的**地址**（读=间接加载 / 写=间接存储）；引用形参在**调用点传地址**、被调点按别名解释（两侧读同一 Type 对象 ⇒ 不会口径漂移）；别名表改**作用域链**（`m_refScopes`） | ✅ **已完成 2026-11-11**：局部引用 + 引用形参两侧对拍 clang 全绿；单测 `RefAlias.*` 7 例 + 集成 tests/lang/test_basics_38（15 检查点）；突变验证 6/6；ctest 421 → **428**；**有意漂移 8 份**（rc 与运行输出逐字节不变，漂移只在汇编文本/段布局）；docs/learn/59 + BUGS.md B6（连带登记 **B58**：const/右值引用形参按值传） |
| 0-6 | **类外定义的限定者判据整条链**（BUGS.md B60） | ★ **静默接受非法程序** + 合法程序走错实体 | `int x; int x::count = 3;` ⇒ clang rc=1 `'x' is not a class, namespace, or enumeration` / minicc rc=0 静默建全局；`int ns1::ns2::b = 5;`（命名空间里没这个变量）、枚举/类模板蓝图限定者同款；`typedef A X; int X::c = 1;`（合法）⇒ clang 定义 `A::c` / minicc 另建 `X::c`。★ 现报错分支是**死代码**（`test_basics_17` 是假绿） | ① Parser 保留限定者组件（不拼平串）；② Sema 单点裁决 class / namespace / enum / 别名 / 蓝图（需补命名空间注册表；现在只有 `m_currentNamespace` 字符串）；③ ODR 键用解析后的实体名 | 四类非法形态 rc=1 且与 clang 同文案；`test_basics_17` 恢复真负向；合法三形态（命名空间类 / 嵌套类 / 别名）rc=0 且落到同一符号 |
| 0-7 | **类模板静态成员的类外定义**（BUGS.md B61） | 缺特性（合法程序被拒） | `template<> int B<int>::c = 1;` / `template<class T> int B<T>::c = 1;` ⇒ clang rc=0 / minicc rc=1 `Expected '(' after function name`（限定名不收 template-id） | Parser 的限定名收 template-id + `template<...>` 前缀在"限定者是模板 id、链尾不是 `(`"时改判静态成员定义 | 两形态 rc=0 并与 clang 对拍；类型不符负例报 `redefinition ... different type` |
| 0-8 | **类体 static 成员解析日志打印空名**（BUGS.md B62，一行） | 观测层（纯日志） | 所有用例打 `[parse:member] ★ '' 是 static 数据成员`（`push_back(std::move(sm))` 之后才读 `sm.name`） | `logParse` 挪到 `push_back` 之前 | 日志出现成员真名；有意漂移仅这一行 |
| 0-9 | **Sema 的 `stack@` 与 CodeGen 实际槽位不一致**（BUGS.md B63） | 观测层（日志/文档与实现不同源） | `struct S{int f(int a){int x=a;return x;}}` ⇒ Sema 日志 `a@-8, this@-16, x@-24` / 汇编 `this→-8, a→-16, x→-32`（成员函数顺序相反；形参后第一个局部差一格）。自由函数：`s@-24` vs `s→-32` | 二选一：① Sema 按 ABI 顺序（sret → this → 形参 → 局部，含 CodeGen 的保留槽）分配；② 明确声明 `stackOffset` 是 Sema 模型、并把 `docs/lines/03` 的对照表改掉 | 日志 `stack@` 与 `-N(%rbp)` 逐名字相等；或文档明确二者不同源 |
| 0-10 | **`const T&` 的两种表示：`makeConst` 不归一**（BUGS.md B64） | 合法程序被拒 + 类型表示不唯一（潜在静默算错） | `typedef int& R; const R r = a;` ⇒ clang rc=0（仅警告 cv 无效）/ minicc rc=1 `Type mismatch … declared 'int& const'`；`int& const` 直接写 clang 报 ill-formed / minicc 建成 `int& const`。★ `isWritableLValueRefType` 第 34 行是**恒假死代码**（同一节点不可能既是引用又是 const） | ① `Type::makeConst`：内层是引用 ⇒ 原样返回（忽略 cv）；② Parser 后缀 const 遇引用 ⇒ 报 `'const' qualifier may not be applied to a reference`；③ 删 `codegen.cpp:34` | `typedef` / `using` / 别名模板三形态 rc=0 且写回生效；`int& const` 与 clang 同文案；`const int&` 零漂移 |
| 0-11 ✅ | **嵌套类的构造/析构身份 + 初始化列表构造目标**（BUGS.md B60） | ★ **合法程序汇编期炸 + 静默泄漏** | `struct Outer{struct Inner{int v; Inner(int x){v=x;}}; Inner m; Outer():m(9){}};` ⇒ clang rc=**9** / 修前 minicc **汇编失败** （`as` 报 `junk '::Inner_Outer::Inner_1'`）；合成 ctor 名字拿登记名 ⇒ `Outer::Mem_int_Outer::Mem_int` 与用户写的口径不一致；成员名泄漏成全局可见（`namespace N{struct S{}; } int main(){ S; }` 静默通过） | 判据单点 `unqualifiedName`（构造函数的名字 = 本类**裸名**）+ `CtorInitializer::{isBaseInit,ctorSymbol}` 由 Sema 回填（`resolveCtorInitTarget` 校验与回填共用 + `pickBestByArgs` 选定）；符号表**只登记自由函数** | ✅ **已完成 2026-11-20**：与 clang 对拍全绿（嵌套/命名空间/成员类模板/类模板内嵌套/new 七类形态）；单测 `NestedCtorIdentity.*` 8 例 + 集成 tests/lang/test_basics_39；突变验证 **10/10**；ctest 436 → **444**；集成 **106 份有意漂移**（合成 ctor/dtor 名字 + 成员函数退出全局符号表，rc 与运行输出逐字节不变，已重刷基线）；docs/learn/62 + BUGS.md B60（连带登记 **B61**：`m_classLocals` 平表） |
| 0-12 | **覆写判定缺"返回类型相同或协变"这道判据**（BUGS.md B65） | ★ **静默接受非法程序** (+ 潜在静默算错) | `struct B{virtual int f(){return 1;}}; struct D:B{double f(){return 2;}};` ⇒ clang rc=1 `virtual function 'f' has a different return type ('double') ... (which has return type 'int')` / minicc rc=0 且 `vtable[0]=D_f`（当覆写、复用基类槽）。协变返回（`B*` → `D*`）同款：能过不是判对，是**根本没判** | 槽位命中的两处（主表 `semantic_analyzer.cpp:2163` / 次表 `:2182`）之后加一次 `Type::equals` 返回类型比对（**不能比 toString 文本** —— 此处形参/返回类型尚未 resolveType）；不等 ⇒ 报 clang 同文案；协变放宽可选。★ 符号 mangling **不动**（Itanium ABI 非模板函数不含返回类型，形参链是对的） | 非法形态 rc=1 且与 clang 同文案；协变返回 rc=0 并与 clang 对拍；既有 444 用例零回归 |
| 0-13 ✅ | **访问控制整体缺失：private/protected 成员被静默放行**（BUGS.md B67） | ★ **静默接受非法程序**（每个 private 成员） | `class A{int v; public: A(){v=1;} int g(){return v;}}; int a.v` ⇒ clang rc=1 `'v' is a private member of 'A'` / minicc **rc=0 静默通过**（`AccessModifier` 全仓只写不读） | 采集：`StaticDataMember` / `FunctionDecl` 补 `access`（parser 五处填）；判据单点 `checkMemberAccess(declClass, declAccess, member, loc)`（public 放行 / 同类放行 / protected + 派生放行 / 其余报 clang 文案）；使用点七处（`inferMember` 五 + `inferCall` 二）；static 的 access 走 `findStaticDataMember` 查**声明表**（符号表管存在，声明表管可见性） | ✅ **已完成 2026-11-29**：与 clang 同文案（`'v' is a private member of 'A'`）；单测 `AccessControl.*` **10 例** + 集成正例 40（7 检查点 rc=0）+ 四个负例 41/42/43/44（rc=1）；突变验证 **9/9**（单测侧与集成侧**两侧全红** —— m9 的集成侧靠负例 44 才可观测）；ctest 453 → **467**；集成 174 → **179** 份；既有 174 份日志**逐字节零漂移**；docs/learn/64 + BUGS.md B67（连带登记 **B68**：合成的默认构造不调基类构造，写本批用例时撞出、未修） |

| 0-14 | **合成的默认构造不调基类构造**（BUGS.md B68） | ★ **静默算错** | `struct B{int p; B(){p=5;} int getp(){return p;}}; struct D:B{}; D d; d.getp()` ⇒ clang rc=**5** / minicc rc=**0**（合成 `D::D()` 只建子对象，`B::B()` 从未被调用；同一缺口的另一半是「不递归成员构造」，B66 末尾已登记） | 合成默认构造按 [class.base.init]/9 的 cascade 依次构造子对象（基类在前、成员按声明序）；判据单点「这个子对象有用户构造吗」与 B66 的 `isTriviallyCopyable` 同源 | 与 clang 对拍 rc=5；成员递归与基类两形态各一例；既有 461 用例零回归 |
| 0-15 ✅ | **构造函数带返回类型未被拒收**（BUGS.md B69） | 中（非法程序不被干净拒收，诊断落在链接期） | `struct T { int T(); };` ⇒ clang rc=1 `constructor cannot have a return type` / minicc **rc=1 但只是链接期** `T::T` 未定义；且 Sema 的「有无显式构造」判据里 `name == ownName` 兜底是**唯一**在拦它的东西 | 判据搬到 parser（唯一同时看得见「返回类型」+「名字是类裸名」的一层）；Sema 只判 `kind == Constructor`，名字兜底删除 | ✅ **已完成 2026-11-29**：`[Parse Error] constructor cannot have a return type`（clang 同位置同文案）；单测 `CtorDecl.*` 3 例 + 集成负例 45（rc=1）；突变验证 **2/2** 两侧全红（★ 集成侧不能只看 rc）；ctest 467 → **471**；集成 179 → **180** 份，既有 179 份**逐字节零漂移**；docs/learn/65 |
| 0-16 ✅ | **成员名字的作用域边界缺失**（BUGS.md B70/B71/B72） | ★ **静默算错 + SIGSEGV** | `struct A{int v;A(){v=7;}int f(){return v;}}; int main(){return f();}` ⇒ clang `use of undeclared identifier 'f'` / minicc **编译 0、运行 SIGSEGV**；顺带撞出 `int g(){return f(2);}` 参数错位（clang 3 / minicc 1） | 键空间唯一标识声明（成员方法只留 `类::方法`，删裸名键）；`a.f()` 与类内裸调用**共用一段判决**（只差搜索起点类）；裸调用改写成 `this->f(...)`（静态方法不改写） | ✅ **已完成 2026-11-29**：单测 `MemberNameScope.*` 5 例 + 集成负例 46/47 + 正例 48（rc=23 双对拍 clang）；突变验证 **3/3** 两侧全红（★ m3 只能由**运行** rc 观测：23 → 10，编译照样 0）；ctest 471 → **478**；集成 180 → **183** 份，既有 180 份**逐字节零漂移**；docs/learn/66 |
| 0-17 ✅ | **限定名的两种口径：源码拼写 ≠ 登记名**（BUGS.md B73） | ★ **静默算错 + 该拦不拦** | `struct A{struct B{struct C{int w;C(){w=5;}int g(){return C::w;}};};};` ⇒ clang rc=**5** / 修前 minicc rc=**1** `Undefined variable 'C::w'`；`A::sm(5)`（`sm()` 与 `sm(int)` 并存）⇒ clang **5** / minicc **2**（选错重载）；`A::f()` 非静态类外无对象 ⇒ clang 拒收 / minicc **编译通过、运行 7** | 换算单点 `registeredClassName(qualifier)`（[basic.lookup.qual]/1 逐段解析：首段走 `lookupVisibleType`、后续段走 `nestedClasses`）；三个使用点（`inferVar` 两 + `inferMember` 一）改传登记名，**诊断文案仍用源码拼写**；`inferCall` 的限定调用分解成「起点类 + 裸成员名」并接进类方法表（第三个入口），非静态 + 无对象 ⇒ 拒收 | ✅ **已完成 2026-11-29**：单测 `QualifiedNameCanon.*` **8 例** + 集成正例 49（rc=44）/ 负例 50（位置 24:15 逐列一致）/ 51（嵌套类限定访问 private）；突变验证 **4/4** 两侧全红（★ m2 在类内不可观测 —— 限定者恰为当前类时与裸调用入口等价，必须用「限定基类」「类外」两形态）；ctest 478 → **487**；集成 183 → **186** 份，既有 183 份**逐字节零漂移**；docs/learn/67（连带登记 **B74**：自由函数重载符号定名冲突） |
| 0-18 ✅ | **基类名的第三种口径：源码写法 ≠ 登记名**（BUGS.md B75） | **大**（四类合法程序被拒收） | `struct Outer{struct Inner{};struct D:Inner{};}` ⇒ clang rc=4 / 修前 minicc rc=1 `Base class 'Inner' not found`；`namespace ns{struct D:B{};}`（clang 5）、跨层裸名（clang 9）、`namespace outer{struct D:inner::B{};}`（clang 7）同样全灭 | 换算单点 `canonicalBaseName(spelled)`：① `registeredClassName`（类作用域可见名，命名空间链逐级外溯）② `m_currentNamespace + "::"` 前缀（★ 带段相对名首段是**命名空间**，①必然落空）③ 都不中 ⇒ **原样返回**（保诊断文案 + 不放行非法程序）；在 `processClassDecl` 继承循环里**写回 AST**，八个消费点不必各换一次 | ✅ **已完成 2026-11-29**：单测 `BaseClassCanon.*` **7 例** + 集成正例 52（rc=26，四类形态合一，双对拍 clang）/ 负例 53（类外裸名仍拒收）/ 54（诊断保留源码写法）；突变验证 **3/3** 两侧全红（★ m3 第一版不可观测：全局作用域下拼不出新名，改观测**诊断文案**才红）；ctest 487 → **495**；集成 186 → **189** 份，既有 186 份**逐字节零漂移**（⇒ 这条缺口此前零覆盖）；docs/learn/68 |
| 0-19 ✅ | **相对限定名的命名空间链不外溯（基类与表达式两域）**（BUGS.md B76） | **大**（合法程序被拒） | `namespace a{namespace b{struct D:b::C{};}}` ⇒ clang rc=8 / minicc `Base class 'b::C' not found`；`outer` 内 `inner::Q::sv` ⇒ clang rc=25 / minicc `Undefined variable` | 换算单点 `canonicalQualifiedName(spelled)`：① `registeredClassName`（类作用域可见名）② **命名空间链逐级外溯**（[basic.lookup.unqual]/7；`a::b` 内写 `b::C` 只拼当前整串会得到 `a::b::b::C`，正确答案在再外一层）③ 都不中 ⇒ **原样**；`canonicalBaseName` 退化成一行转发；表达式域四个使用点接入 + `inferVar` 符号表**先原拼写、查不到再按登记键查** | ✅ **已完成 2026-11-29**：单测 `QualifiedNameNsChain.*` **6 例** + 集成正例 55（rc=25，两域合一，双对拍 clang）/ 负例 56（rc=1，诊断含 `NoSuch::Q::sv`）；突变验证 **4/4** 两侧全红（★ m2 只拼当前整串 vs m4 整档退场 ⇒ 证明「当前档」与「外溯」各自承重）；ctest 495 → **503**；集成 189 → **191** 份，既有 189 份**逐字节零漂移**；docs/learn/69（连带登记 **B77**：初始化列表不认限定构造名，parser 层） |
| 0-20 ✅ | **多继承 this 调整量算了三遍：thunk 形参是装饰**（BUGS.md B78） | 中（潜伏错位，无测试可观测） | `D : A, B` 经 `B*` 调覆写函数，`this` 调整量 `-16` 在 Sema `thunkAdjust`、次表头 offset-to-top、thunk 运行期 `vptr[-2]` 三处各算一遍，而 `emitThunk` 的形参只进注释 ⇒ 任一处漂移则"标签说 16、实际加 -24"，编译链接 rc 全过 | 唯一计算点：`BaseSubobject::offsetToTop`（`[relocate]` 与 `offset` 同处产出）；Sema 覆写裁定与 CodeGen 次表头都读它；`emitThunk` 改用形参发射 `addq $常量, %rdi`（Itanium §2.4 的 non-virtual thunk，调整量是编译期常量），去掉 `vptr[-2]` 访存 | ✅ **已完成 2026-11-29**：单测 `ThunkAdjust.*` **4 例**（thunk 不含 vptr 读取 / 次表头值 == thunk 立即数 / 主表头为 0 / 单继承不发 thunk）+ 集成正例 57（rc=52，双对拍 clang；★ 覆写函数**读字段**，this 错位必然改值）；突变验证 **3/3** 两侧全红（m1 符号取反 ⇒ 46；m2 计算点算错 ⇒ 101；m3 两处脱钩 ⇒ 101，★ 编译链接全过只有运行值变）；ctest 503 → **508**；集成 191 → **192** 份，既有基线 **4 份有意漂移**（thunk 体），rc/运行输出逐字节不变；docs/learn/70 |
| 0-21 ✅ | **限定名的答案来自名字表（判据搬进表 + 分析期从 AST 自灌）**（BUGS.md B79） | **大**（判据两份来源；作用域事实只活在解析它的那个 Sema 里） | `outer` 内 `inner::helper()` / `inner::gv` 修前**靠 `inferCall`/`inferVar` 各自的兜底扫描**才过（同一问题三处实现）；把判据换成查表后 **9 个既有单测立刻红** —— 它们 `Parser parser(...)` 之后另起 Sema 分析，表里一片空白 | 判据搬进 `ParseScopeTable::canonical(spelled, startPath)`（首段由内向外 / 后续段不外溢 / 末段存在性守卫 / 按**整对** `"::"` 切段）；`canonicalQualifiedName` 退化成适配器，`registeredClassName` 删除；`analyze()` 开头 `seedNameScopes` 从 **AST** 重灌作用域名（命名空间/类/嵌套类）⇒ 答案只取决于 AST | ✅ **已完成 2026-11-29**：单测 `ParseScopeCanonical.*` **6 例** + `CanonicalScopeSource.*` **3 例** + 集成正例 58（rc=22，双对拍 clang）/ 负例 59（rc=1，诊断保留 `inner::NoSuch`）；突变验证 **4/4** 两侧全红（m1 适配器恒等 / m2 首段不外溯 / m3 存在性守卫退场 / m4 切段退化；★ m3 的集成观测点必须专门造"限定者存在、末段不存在"的形态）；ctest 508 → **518**；集成 192 → **194** 份，既有基线**只有两处措辞有意漂移**（`（可见名 ≠ 登记名）`），其余逐字节零漂移；docs/learn/71 |
| 0-22 ✅ | **多继承虚表与 Itanium ABI 对齐**（BUGS.md B80/B81/B82） | ★ **静默错答 + SIGSEGV + 静默越界** | ① 覆写**次基类**虚函数不在主表占槽（Itanium 2.5.2 的例外只覆盖主基类）⇒ `D : A, B` 的 `_ZTV1D` 少一格；`E : D` 再覆写 ⇒ 经 `D*` 的虚调用在主表搜不到槽、**退化成直接调用**（clang 231 / minicc 200）② 次表段不随继承传递 ⇒ `B* pb = &e; pb->h()` clang 231 / minicc **200**，隐式构造时 SIGSEGV（叠加 B68）③ `struct D : A, B {}`（自身无字段）的 `totalSize` 被捷径拍成 8（clang 16）⇒ 次 vptr 写到分配外 | 段模型独立成 `VTableSegment`（owner / offsetInOwner / offset / ott / entries），`BaseSubobject` 退回纯对象布局；主表占槽判据收成 `!overriddenInPrimary` 一条；段随继承整段承接；删除 `totalSize = 8` 捷径 | ✅ **已完成 2026-12-08**：单测 `VTableSegments.*` **6 例** + 集成 14/15/16（rc=231/200/2，逐条双对拍 clang，`_ZTV1E` 与 clang 逐槽同序）；突变 **3/3** 两侧全红（主表不占槽 ⇒ 200；段不继承 ⇒ SIGSEGV；尺寸捷径 ⇒ guard 被冲得 101）；ctest 524 → **530**；集成 197 → **200** 份，既有基线 **8 份有意漂移**；docs/learn/73 |
| 0-23 ✅ | **对象布局与虚表组统一定稿**（TODO §N4；连带 BUGS.md B83/B84） | ★ **静默算错 + 静默偏差** | ① thunk 调整量按「段偏移取反」算 ⇒ 目标属于中间基类时 this 错位（`E : Y, D` 经 `A*` 调 f：clang 3 / minicc **88**）； ② 基类摆放与字段起点两处硬编码 8 字节对齐 ⇒ `Z : X, Y {int z;}` 偏移 `0/8/16`、sizeof **20**（clang `0/4/8`、12）； ③ 主表独走 `vtableEntries`、次表走 `vtableSegments`，两套表示各自寻址 | 段为虚表唯一表示（第 0 段 = 主表），`VTableEntry` 删 `index` 改 `addressPointOffset`； `finalizeClassLayout` 一次定稿（摆子对象 → 摆字段 → 排虚表组 → 三条自检）； thunk 通用式 = 目标子对象偏移 − 段偏移，且沿段自己的路径查 | ✅ **已完成 2026-12-08**：单测 `ClassLayoutFinalize.*` **9 例** + 集成 mi_17（rc=55）/ mi_18（rc=231）双对拍 clang；突变 **5/5** 两侧全红（★ 对齐类突变**运行 rc 抓不到**，观测点只能放布局产物）；ctest 530 → **539**；集成 200 → **202** 份；既有基线 **168 份日志 / 33 份汇编漂移，rc 与运行输出 0 份变化**；docs/learn/74 |
| 0-24 ✅ | **模板实参的类型/表达式分界：名字开头的实参被 parseType 吃掉半截**（BUGS.md B85） | **大**（合法程序被拒，且诊断指错位置） | `const int a = 5; Box<a + 1> b;` ⇒ clang rc=**6** / minicc **rc=1 `use of undeclared identifier 'Box'`**（`parseType` 吃掉 `a` 后停在 `+`，`expect('>')` 失败 ⇒ 整条声明退化成比较链 `Box < a + 1 > b`）；`Box<-a>`、`Box<a ? b : a>` 同灭；`Box<foo()>` 也报 `Box` 未声明。`Box<a>` 能过靠 Sema 事后用常量表重解，兜的恰好是最简单那种形态 | 判据从"第一个 token"改成"**试探结束位置**"：试探 `parseType()`，成功且停在 `,`/`>` 上才算类型实参，否则 `TokenCheckpoint` 整条回滚落常量表达式；不补特例清单（[temp.arg]/2 的"歧义解为 type-id"只在两边都读得通时生效） | ✅ **已完成 2026-12-08**：单测 `TemplateArgExpression.*` **7 例** + 集成 tmpl_80（rc=**70**，四形态合一，双对拍 clang）/ tmpl_81（rc=1，诊断指向实参）；突变 **3/3** 两侧全红（后缀判据退场 / 求值失败不报错 / 回滚保留试探日志）；ctest 539 → **546**；集成 202 → **204** 份，**既有 202 份逐字节零漂移**；docs/learn/75 |
| 0-25 ✅ | **布尔/字符字面量作 NTTP 常量表达式（TODO O 组第 1+2 条）**（BUGS.md B86） | **大**（合法程序被拒，且断在两层） | `K<true + 1>` / `K<'A' + 1>` ⇒ clang 2 / 66，minicc **rc=1 `use of undeclared identifier 'K'`**：① 语法层 —— 四支字面量分支里只有 `-Int`/`Int` 带 `isExprContinuation` 前瞻，`KwTrue/CharLiteral` 两支没有 ⇒ `true` 被当成整个实参、`+ 1` 让 `expect('>')` 失败、整条声明退回比较链；② 求值层 —— 就算放行，`foldNode` 只认 `NodeKind::IntLiteral`，Bool/Char 节点折不出来 | 两支补齐同款前瞻（判据仍是那一条「后面还接着运算符吗」）；折叠输入面收成 `literalValue`（Int/Bool/Char 三选一）。★ **只修一层不可观测**：修语法不修求值 ⇒ 诊断变成「不是常量表达式」，仍错；修求值不修语法 ⇒ 代码执行不到 | ✅ **已完成 2026-12-10**（含同日完成的 O 组第 3 条「折出字面量丢形态」）：单测 `ConstFoldLiterals.*` **7 例** + 集成 tmpl_82（rc=**191**，六形态合一）/ tmpl_83（rc=**43**，`auto` 与 `int` 形参的 long 形态），双对拍 clang；突变 **4/4** 两侧全红（前瞻退场 ⇒ 诊断回落 / 布尔取值取反 ⇒ rc 172 / 字符取值 +1 ⇒ rc 193 / 折出字面量丢形态 ⇒ `'N' := long` 消失，★ 运行 rc 仍是 43 抓不到）；ctest 546 → **553**；集成 204 → **206** 份，**既有 204 份逐字节零漂移**；docs/learn/76 |
| 0-26 ✅ | **模板实参三处「写了但没人看」：空实参表 / 依赖表达式 / 跨层默认值**（BUGS.md B87） | **大**（合法程序被拒 + **静默算错**） | ① `S<>` 与裸 `S` 的实参表都是空 vector ⇒ 判据 `!templateArgs.empty()` 认不出模板 id：`S<> s;` 报「没给实参」、`test<int>::test2<>` 报「没有叫 test2 的类型」② `Buf<M + 1>` 与 `int a[N]` 的形参挂在 `ExprPtr` 上，替换引擎按 `TypePtr` 递归 **0 次访问** ⇒ 求值期报「不是常量表达式」③ 内层 `template<class A = T>` 的 `defaultArg` 在克隆 `TemplateDecl` 时整块跳过（`grep defaultArg` = 0 次）⇒ 外层 `T := int` 之后 A 仍悬空，**字段宽度静默变错** | `Type::hasExplicitArgs` 承载 Empty ≠ Absent（parser 三处置位，判据换五处）；`substituteType` 的 Array 支与值实参支接 `cloneExpr`；`cloneTemplateParams` 搬运内层模板时把 `defaultArg` 按外层表固化。★ 三处必须同批：不修①走不到③，不修③则①修完立刻暴露悬空默认值 | ✅ **已完成 2026-12-10**：单测 `EmptyTemplateArgs.*` 5 例（含别名模板）+ `DependentExprArgs.*` 3 例 + 集成 tmpl_84（rc=**70**，空表 + 跨层合一）/ tmpl_85（rc=**136**，值实参 + 数组尺寸合一），双对拍 clang；突变 **4/4** 两侧全红（判据退场 ⇒ 诊断回落 / 跨层固化退场 ⇒ **rc=100**，字段宽度静默变窄 / 值实参退场 / 尺寸位退场）；ctest 554 → **562**；集成 206 → **208** 份，**既有 206 份逐字节零漂移**；docs/learn/77 |
| 0-27 ✅ | **成员调用入口两条前置判据各缺一半：对象类型不剥引用 / 实参个数不参与筛选**（BUGS.md B88） | **中**（静默假阳性：探测型 decltype 答错，无任何报错） | ① `inferCall` 推 `memberCallClass` 只剥指针 ⇒ `declval<T>()` 的 `T&&`、`C&`、`const C` 都认不出是类，掉进无择优兜底（`[call] begin() → int (callee type)`）② `inferMember` 查方法固定元数 `-1` ⇒ "有同名方法"被当成"能这样调用"：`declval<OnlyInt>().begin()`（只有 `int begin(int)`）探测**假阳性**（clang 替换失败） | ① 对象归一补两步（剥引用 / 剥 const，由外向内）；② `MemberExpr::callArity` 记录调用点实参个数（`-1` = 只是成员访问，不能按 0 筛），`findMethodInHierarchy`/`findMethodInClass` 新增 arity 判据。★ 两条必须同批：不修①走不到②，只修①则假阳性变成"稳定错" | ✅ **已完成 2026-12-14**：单测 `MemberCallArgs.*` **4 例** + 集成 tmpl_86（rc=**95**，六项探测 + 重载形态，双对拍 clang）；突变 **2/2** 两侧全红（剥引用退场 ⇒ `[class-scoped member call]` 消失 / 元数不传 ⇒ `(method, virtual)` 出现）；★ 观测点是**日志形状不是 rc** —— 老路径兜底对简单形态也能答对；ctest 562 → **566**；集成 208 → **209** 份（新增 tmpl_86，并把上一批漏刷的 tmpl_84/85 纳入），13 份漂移逐份说明；docs/learn/78 |
| 0-28 ✅ | **对象类型归一是固定顺序单趟：`const C* const p; p->v` 被拒收**（BUGS.md B89） | **中**（合法程序被拒收；诊断 `non-class type 'const C*'` 不指向根因） | 三步归一固定顺序（箭头 → 引用 → const）在 `Const(Pointer(Const(C)))` 上断掉：外层 const 让解指针落空，剥出指针后没人回头解引用；且 `inferCall` / `inferMember` 各有一份归一 | 新增 `normalizeObjectType()` 循环剥引用/const、指针按 `derefPointer` 只解一层；两个入口共调一份 | ✅ **已完成 2026-12-16**：单测 `MemberObjectNormalize.*` **4 例** + 集成 tmpl_87（rc=**63**，四形态字段 + 两形态成员调用）+ 负例 basics_63（rc=1，`C**` 只解一层）；突变 **2/2** 两侧全红（循环退回单趟 ⇒ `non-class type` 诊断出现 / `derefPointer` 不置假 ⇒ 负例诊断消失）；ctest 566 → **570**；集成 209 → **211** 份，既有 209 份逐字节零漂移；docs/learn/79 |
| 0-29 ✅ | **类型名解析按运行期命名空间拼串：模板实例内短名类型 / 命名空间短名模板 id 落空**（BUGS.md B90） | **高**（合法程序被拒收：`m_currentNamespace` 为空时模板字段短名 `C`、短名模板 id `D<int>` 全灭） | `lookupVisibleType` / `resolveType` 用运行期 `m_currentNamespace` 拼候选名，而实例化在 `main` 触发；模板名键是全限定名；克隆实例的嵌套类/别名没进表 | `lookupVisibleType` 内核改 `ParseScopeTable::canonical(name, 显式声明语境起点)`；模板名走同一换算；新增 `declareInPath` + `registerClassScopeNames` 补登实例作用域；别名 seed | ✅ **已完成 2026-12-17**：单测 `TypeNameScope.*` **9 例** + 集成 tmpl_88（rc=**127**）+ 负例 basics_64（rc=1，`unknown type name 'NoSuch'`）；突变 **3/3** 两侧全红；ctest 570 → **579**；集成 211 → **213** 份，既有 211 份逐字节零漂移；docs/learn/80 |
| 0-30 ✅ | **类内限定拼写 `A::B` 认不出自身类（injected-class-name 限定形态）**（BUGS.md B91） | **高**（合法程序被拒收；嵌套类形态 SIGSEGV 爆栈） | `namespace A { struct B { A::B* p; }; }` ⇒ 修前 rc=1 `unknown type name 'A::B'`；`struct A { struct B { A::B* p; }; };` ⇒ 修前 **rc=139**（`resolveType` 无限递归）；clang 均合法。类类型登记晚于字段解析，而 ② 自身类判据要求裸名 ⇒ 限定拼写被挡、落进未登记区 | ② 判据放宽为 `registered == cls`（裸名维持 `[sema:self]`、限定拼写 `level=3` 静默 / `[sema:nested]`）；限定名分支加防复入守卫 | ✅ **已完成 2026-12-18**：单测 `QualifiedSelfType.*` 6 例 + 集成 basics_65（rc=31，双对拍 clang）+ 负例 basics_66（rc=1）；突变 2/2 两侧全红；全量 ctest 587/587；集成基线 213 → 215（既有逐字节零漂移）；docs/learn/81 |
| 0-31 ✅ | **限定拼写的类内成员类型落空 + 非静态数据成员缺不完整类型检查（崩溃）**（BUGS.md B92/B93） | **高**（非法程序 rc=139 SIGSEGV；合法别名/嵌套类限定引用靠兜底、日志口径错） | `namespace A { struct B { using C = A::B; A::B::C* c; }; }` ⇒ 修前日志走 `[sema:nested]` 兜底；`A::B::C c;`（值成员）/ `struct B { B b; };` ⇒ clang rc=1 `field has incomplete type`，修前 minicc **rc=139**（`alignOf` 无限递归）；② 别名/嵌套类分支用完整 `name` 查表（键是裸名 `C`、qualified 重复拼前缀） | ② 成员名统一取末段（`qualified = cls + "::" + member`，与 self 判据同口径）；字段循环补 `isCompleteClass` 检查（m_classTypes 已登记 + 非前置声明），诊断复刻 clang aka 文案 | ✅ **已完成 2026-12-18**：单测 `QualifiedMemberType.*` 8 例 + 集成正例 basics_67（rc=3，双对拍 clang）+ 负例 basics_68（rc=1）；突变 2/2 两侧全红；全量 ctest 597/597；集成基线 215 → 217（既有逐字节零漂移）；docs/learn/82 |
| 0-32 ✅ | **内置 std shim 的名字归属靠 ④ 兜底按 currentNs 拼串：std::false_type 不在名字表的 std 层**（BUGS.md B94） | 低（rc 与日志碰巧不变，判决路径错） | `namespace N { std::false_type x; }` 修前 ① canonical 落空 ⇒ ④ 拼 `N::std::false_type` 落空、外溯到全局拼出原样才命中；`namespace std { false_type x; }` 把 `std` 当当前命名空间拼出 `std::false_type` | 构造函数预置块（与 `std::declval` 同一处）在名字表登记 `std` 命名空间层的 `false_type` / `true_type`（Type 位）；④ 注释更新不再承载 shim | ✅ **已完成 2026-12-21**：单测 `BuiltinStdScope.*` 5 例 + 集成正例 basics_69（rc=31，双对拍 clang）+ 负例 basics_70（rc=1）；突变 2/2 单测侧红（★ 观测点是名字表分类不是 rc）；全量 ctest 602/602；集成基线 217 → 219（既有逐字节零漂移）；docs/learn/83 |
| 0-33 ✅ | **模板实参的裸值名在 Parser 被先当类型：分流拖到 Sema 重解**（BUGS.md B95） | 低（语义结果对，判决路径错：parser 记 `(type) a` 再由 Sema 按 NTTP 位重解） | `const int a = 5; Box<a>` 修前 `parseType` 建 `Class("a")`，Sema 用常量表重解；`parseType` 是纯语法入口不查名字表 | Parser 名字角色谓词收口（`isDeclaredName`/`isTemplateName`/`isValueName`/`isValueOnlyName` 委托 `nameBits`）；`parseTemplateArgumentList` 对纯值名直接走常量表达式分支；依赖形参 / 模板名 / 限定名不短路 | ✅ **已完成 2026-12-23**：单测 `TemplateArgExpression.*` 7 例（契约改名 `BareValueNameBecomesValueArg`）；全量 ctest 602/602；集成 219 份仅 `test_tmpl_76` 一份日志有意刷新（rc / 汇编 / 运行不变）；docs/learn/84 |
| 0-34 ✅ | **Parser 四处手写判定不完整：默认实参猜形态 / 数组 type-id 缺后缀 / 模板实参表达式白名单漏比较**（BUGS.md B96） | 中（合法数组 type-id 拒收、默认实参种类静默错、比较表达式实参截断） | `template<int N = int>` 静默当类型；`template<int N = 1 + 2>` 在 `+` 处 `expect('>')` 失败；`K<true < false>` 被 `isExprContinuation` 漏掉；`using A = int[3]` / `Box<int[3]>` 缺数组后缀 | 五个协作者收口：`ParseProbe`（tryParse/lookahead）、`NameClassifier`、`LiteralReader`、`TypeIdParser`（parseTypeId/parseArraySuffix）、`TemplateArgumentParser`（按 kind 分流 + 统一表达式出口）；Sema `foldValueArgument` / `materializeDefaultArgument` 折叠依赖默认表达式并校验归一 | ✅ **已完成 2026-12-23**：单测 `test_parser_collaborators.cpp` 14 例（默认实参 11 / 表达式 2 / 数组 1）+ 集成正例 tmpl_89（rc=255，双对拍 clang）+ 负例 tmpl_90/91（rc=1）；全量 ctest 619/619；集成 219 → 222（既有 219 份逐字节零漂移）；docs/learn/85 |

### 0.2 主线 L：对象模型与布局原理（★ 2026-11-20 用户定向）

**为什么有这条线**：2026-11-20 用户把学习目标从"模板机制"明确为
"**C++ 原理 + 布局原理**"。模板线（§0.4 主线 K）已到收尾，而布局线在本项目里
**只走了前一半** —— 会写"布局的表"（偏移累加 + 多继承子对象），还没碰"布局的规则"
（对齐 / EBO / 平凡性 / 虚继承 / 生命周期）。三个空白是当天实跑探针确认的：

| 探针（2026-11-20 实跑） | clang | minicc |
|---|---|---|
| `struct S{int v; S(){v=1;} S(const S& o){v=o.v+10;}}; S a; S b=a;` | rc=**11** | ~~rc=**1**（用户写的拷贝构造**从未被调用**，走的仍是逐字节拷贝）~~ ⇒ ✅ **已修**（B66 / learn/63，现 rc=11） |
| `struct D : virtual B { int y; };` | rc=3 | **解析期拒收**（`Expected base class name: got 'virtual'`） |
| `struct E{}; struct D{E e; int v;}; sizeof(D)` | 8 | **没有 `sizeof`**（`use of undeclared identifier 'sizeof'`）⇒ 布局无法与 clang 对拍 |

**批次（执行序）**：

| 批 | 要回答的原理问题 | 现状 | 落点 | 验收 |
|---|---|---|---|---|
| L1 | 为什么 `struct {char c; int i;}` 是 8 不是 5？数组步长为什么必须等于 sizeof？ | 布局只有顺序累加 + 4/8 字节宽；无 `sizeof`/`alignof` | `Type` 引入 `alignment`；`computeClassLayout` 按 [basic.align] 算对齐与尾部补齐；Sema 把 `sizeof`/`alignof` 折叠成常量（CodeGen 空操作） | 与 clang 对拍 20 个结构的 `sizeof`/`alignof`；既有集成用例零回归（或有申报的漂移） |
| L2 | 为什么 `sizeof(D)` 可能比成员之和更小（EBO）？哪些类能 `memcpy`？`S b = a;` 为什么必须调拷贝构造？ | ✅ **第一步已完成**（B66 / learn/63）：六个特殊成员全部生成、`isTriviallyCopyable` 判据落地、`S b = a` 走真实拷贝构造（rc=11）。⬜ 仍缺：EBO 摆放、`trivial` / `standard-layout` 两档细分、用户可写 `operator=`（要 M0 运算符重载） | `[class.prop]` 三条判据（trivial / standard-layout / trivially_copyable）+ EBO 摆放 + 用户定义的拷贝/移动构造与赋值（rule of five） | 对拍 sizeof；`S b = a` 走用户拷贝构造（rc=11）✅；平凡性判定表 + `memcpy` 边界用例 |
| L3 | 虚继承：为什么 `&d.Base` ≠ `&d`？为什么虚基类只由**最派生类**构造？ | 解析期直接拒收 | 虚基类偏移表（Itanium §2.6）+ 共享子对象 + 构造顺序（最派生类负责虚基类） | 菱形虚继承的 sizeof / 逐字段偏移与 clang 对拍 |
| L4 | placement new 之后为什么需要 `launder`？类型双关为什么必须 `memcpy`？ | 无显式析构调用、无存储期模型 | 显式析构语法 + placement new + [basic.life] 语义演示（复用现有 RAII 析构机制） | 与 clang 对拍 placement new / 显式析构场景 |
| L5（可选） | 位域怎么装进 4 字节？union 的活跃成员是谁？ | 解析期都没有 | 位域打包规则 + union 布局与活跃成员 | 与 clang 对拍 sizeof / 位域读写 |

**排序理由**：L1 成本最低，却是唯一能把"布局"从"看自家日志"变成"**与 clang 对拍**"的地基
（没有 sizeof/alignof，后面三批都没法验证）；L2 依赖 L1 的尺寸模型；L3 最硬，
依赖已有的多继承子对象机制；L4 与 L2 的平凡性判据互为印证。

**产物**：每批必须出 `docs/learn/NN` + 单测 + 集成用例 + 突变验证脚本；
只有接口/契约变更才写 `docs/specs` / `docs/designs`（判据见 06 §2.0）。

### 0.3 主线 M：STL 还原与「自举」（★ 2026-11-20 用户定向）

**为什么有这条线**：2026-11-20 用户第二次定向 ——"**会逐渐还原 STL 中主要数据结构，
从它们实际出发，理解 STL 编译器**"。这条线与 §0.2 主线 L 是同一件事的两面：
L 回答"布局的规则是什么"，M 回答"**规则在真实代码里长什么样**"。

★ **关键事实（先讲清，否则会做错方向）**：本项目**已经有一套 5826 行的 ministl**
（`ministl/include/ministl/`：vector / list / map / set / unordered_map / hash /
algorithm / ranges / iterator / memory / type_traits / utility / function），
**但它跑在宿主 clang++-18 上**（`ministl/tests/*.cpp` 用 gtest，`add_subdirectory(ministl)`）。
其中 `map.h:75 operator=`、`map.h:101 operator[]` 这些**minicc 根本解析不了**。

⇒ 所以这条线**不是"从零写 STL"**，而是 **"让 minicc 自己编得过 ministl"** ——
编译器与标准库互为对方的试金石：库逼出编译器缺哪条语言规则，编译器逼出库的哪些写法
其实依赖了实现细节。这就是"理解 STL 编译器"的实质闭环，也是本项目最好的自举目标。

**探针（2026-11-20 实跑，`build-linux/minicc` vs `clang++-18 -std=c++20`）**：

| 能力 | 探针 | clang | minicc | 对 STL 的影响 |
|---|---|---|---|---|
| 成员 `operator[]` | `int& operator[](int)` | 7 | ✅ **7（M0 已通）** | ★ **容器接口本身**（vector/map/unordered_map） |
| 成员 `operator=` | `S& operator=(const S&)` | 5 | ✅ **5（M0 已通）** | 每个容器都要 |
| 成员 `operator()` | 仿函数 / 比较器 | 4 | ✅ **4（M0 已通）** | ★ 排序策略、`hash`、`function` |
| 迭代器 `operator*` / `++` | `It& operator++()` | — | ✅ **M0 已通** | ★ list/map 迭代器（vector 可用裸指针绕开） |
| 非成员 `operator<` | `bool operator<(const S&, const S&)` | 5 | ✅ **5（M0 已通）** | 有序容器比较 |
| `noexcept` | `void set(...) noexcept` | 3 | ❌ 解析拒收 | 库的标准签名到处有（纯语法糖，可忽略） |
| C 风格 / `static_cast` | `(int)d`、`static_cast<double>(i)` | 3 | ❌ 解析拒收 | 分配器、哈希、大小计算到处用 |
| 浮点字面量 | `double d = 1.5;` | 0 | ❌ 词法把 `.5` 当成员访问 | hash/浮点用例 |
| 数组 `new` / `delete[]` | `S* a = new S[3]` | 9 | ❌ 语义错误（只支持单对象） | ★ 容器的连续块分配 |
| placement new | `new (buf) S()` | 8 | ❌ 解析拒收 | ★ allocator / `function` 的 SBO |
| 数组初始化列表 | `int a[3] = {1,2,3}` | 3 | ❌ 解析拒收 | 小型查找表 |
| 类模板偏特化 | `struct ITraits<T*>` | ✅ 6 | ✅ **6（已通）** | ★ 好消息：`iterator_traits` 的地基已在 |
| `new` / `delete` / 指针链 | `a->next = b` | ✅ 0 | ✅ 0 | list/map 节点 |

**批次（执行序，M0 是硬门槛）**：

| 批 | 要回答的问题 | 依赖 | 验收（与 clang 对拍） |
|---|---|---|---|
| **M0** ✅ | 运算符重载到底该在 AST 的哪里落地？（成员/非成员、重写集、`operator[]` 的引用返回） | 无（★ 但**卡着整条线**，故排第一） | ✅ **已完成 2026-12-25**：上面 6 条运算符探针全通（`[]`/`=`/`()`/`*`/前缀 `++`/非成员 `<`，rc 25/6/7/6/5 双对拍 clang）；`vector` 对外接口能过 minicc 解析。实现保留运算 AST + Sema 回填 `operatorCall`；单测 11 例、集成正例 71 + 错误用例 72~74、突变 3/3 两侧全红、ctest 631/631、集成 226 份零漂移；文档 docs/learn/87 |
| **M1** | 三指针布局为什么是 24 字节？扩容为什么是倍增而不是 +1？迭代器为什么可以是裸指针？ | L1（尺寸/对齐）、M0 | `sizeof(vector<int>)==24`、`size/capacity` 序列与 clang 版逐位相同 |
| **M2** | 链表迭代器为什么要重载 `*` `->` `++`？迭代器失效的边界在哪？ | M0 | `list` 遍历/插入/删除 rc 与 clang 版一致 |
| **M3** | `iterator_traits` 为什么必须**偏特化 `T*`**？算法怎么做到不关心容器？ | M1/M2 | 同一个 `distance()` 对裸指针与链表迭代器都正确 |
| **M4** | allocator 为什么要 placement new + 显式析构？`rebind` 解决什么？ | L4、M0 | 用 allocator 造对象再手工析构；SBO 不分配堆 |
| **M5** | 红黑树的不变式怎么在代码里体现？哈希桶为什么链地址？ | M0~M4 | `map`/`set` 有序性 + `unordered_map` 桶链，与 clang 版输出对拍 |
| M6（可选） | `function` 的 SBO、`ranges` 的视图惰性求值 | M4 | 小对象不分配堆 |

**排序理由**：M0 不是"最理论"的，却是**唯一让后面五批可以开始**的
（没有 `operator[]`，vector 连声明都写不出来）—— 这与 §0.2 把 L1 排第一同理：
**先解掉"挡在所有东西前面"的那一个**。M1 是第一个能用 `sizeof` 与 clang 对拍的容器，
所以它紧跟 L1 之后最划算。

**产物**：每批必须出 `docs/learn/NN` + 单测 + 集成用例 + 突变验证脚本；
★ M 线的额外验收标准是**双栖**：同一份 `ministl` 头文件既过 `clang++-18` 也过 `minicc`。

### 0.4 批 1~6：主线 K —— 模板线收尾六项（理论密度高）

明细见 **§1**（每项含：标准章节 / clang 参照 / 实测现状 / 落点 / 验收 / 产物）。

| 序 | 项 | 性质 | 一句话 |
|---|---|---|---|
| K-1 | 别名模板的**偏特化 / 显式特化** | 诊断不对（clang 也拒） | 这两种写法在标准下**非法**（clang 明确报错）⇒ 目标不是"支持"，是**拒得与 clang 逐字相同** |
| K-2 | 偏特化模式里的**值位**（待推导名形态） | ★ **静默选错** | `Box<int,N>` 匹配不上 ⇒ 静默退回主模板 |
| K-3 | `template<auto V>` 的**偏特化** | ★ **静默选错** | 静默退回主模板 ⇒ 成员集不同（clang 选偏特化） |
| K-4 | 模板模板形参：**形参包 / 默认实参 / 嵌套**（depth>1） | 功能缺失 | 三种写法 clang 全接受，minicc 全拒；★ 批 0-4 之后**形参表只剩一份实现**，K-4 只需改自由侧那一处，成员侧自动跟随 |
| K-5 | **类外定义特化成员** | 功能缺失 | clang 接受，minicc 解析期拒 |
| K-6 | **函数模板的显式 NTTP 实参** | 功能缺失（已响亮拒收，文案自造） | `add<4>(1)` ⇒ 先改 clang 同款文案，再真支持 |

★ **K-1 的方向要单说**：别名模板**不能**偏特化也不能显式特化（[temp.alias]/1）——
clang 的措辞是 `partial specialization of alias templates is not permitted` /
`explicit specialization of alias templates is not permitted`。
所以 K-1 是"**把非法程序拒得更准**"，**不是**"补一个特性"。
★ 这类"缺口其实是缺口"的条目最容易被后来的会话读成"待实现"—— 故在此单列一行说清方向。

### 0.5 降级区：语法面欠账（**不占主线位**）

触发条件：① 用户点单；② 主线 K 收尾后按余量捡；③ 某条欠账被别的特性**依赖**时顺手做。
共同形态：多为**语法面**（解析糖一类），理论点薄、clang 参照分散 ⇒ 不单独成批。

| 项 | 来源 | 现状一句话 |
|---|---|---|
| ④ [stmt.ambig] 完整裁决 | learn/36 §7 | 语句层只判了"声明 vs 表达式"，完整四选一（表达式/声明/标签/歧义）未做 |
| ⑥ 后置 const 的重载区分 + const 正确性检查 | learn/36 §7 | 后置 const 不参与重载；`const a.v = 5` 宽松放行（clang 拒收）⇒ **宽方向** |
| 类外成员定义 `int C::f() const {}` | learn/36 | 类外定义只做了 static 成员（`int C::g = 1;`），方法没有 |
| 函数默认实参 | learn/20 | `void f(int x = 0)` 不解析 ⇒ enable_if 惯用法写不出 |
| 函数形参里的 decltype 依赖表达式 | learn/20 | `f(T t, decltype(t.begin())* g)` 推导期不绑定 t |
| 限定名调用成员函数 `d.Base::f(2)` | learn/36 §7 | B21 只管数据成员 |
| `using Base::f;` 拉回被隐藏的名字 | learn/36 §7 | 无 using 声明 |
| 派生类到基类的引用绑定 `Base& b = d;` | learn/36 §7 | — |
| 转换等级排序 [overload.icp] | learn/36 §7 | 择优只有"精确 → 可隐式转换 → 首个" |
| `v[i]` 的值类别按 `at()` 返回类型判定 | learn/36 §7 | 现按节点种类判 |
| `operator|` / `operator||` 那半边 | learn/20 | 依赖 `std::enable_if_t`（类型级条件选择） |
| `std::enable_if_t` 类型级条件选择 | learn/27 | 需别名底层类型能表达 `cond ? X : Y` |
| 区间 for / 赋值表达式化 | 主线 C 剩余 | for-range 与 `for(...; i=i+1)` 的赋值表达式化 |
| constexpr 函数 / `if constexpr` / 浮点折叠 | 主线 D 剩余 | 需可解释器求值器 |
| `T[N]` 数组类型偏特化 | 主线 E 延伸 | 需给 `TypeKind::Array` 开偏特化路径 |
| 字面量溢出自动升格 / `\x` `\u` 转义 / 非整型 NTTP | learn/35 §5 | — |
| 纯右值 CTAD / 拷贝推导 / 聚合推导 / 指引参与重载决议 / CTAD 用于 `new` | learn/28 §5 | — |
| 全局限定名 `::X`（`::g` / `::N::S`） | B54 | Parser 在表达式/类型位置直接拒收 `::`（"Unexpected token '::'"）；即使放行，Scope 表的空段分支也只是**跳过**、不把路径落到全局层（`parse_scope.cpp:167` 注释与实现不符）⇒ 要修得**两处一起**改 |
| 模板类 static 数据成员：类外定义 + 类型限定读写 | 手工探针 2026-11-19 | **未实现（clang 接受、minicc 拒 ⇒ 按 §0 判据属"功能缺失"，不计入 BUGS.md）**。① `template<typename T> int Box<T>::intValue = 5;` 解析期就拒（`[Parse Error] at '<': Expected '(' after function name` —— `parseFunctionDecl` 不认 `Box<T>::` 作限定符）⇒ 实例永远拿不到存储；② `int a = Box<int>::intValue;` 类型限定访问查符号表全名 `Box_int::intValue`（`semantic_analyzer.cpp:5027`）查不到，报 `no static member 'intValue' in class 'Box_int'`（★ 文案误导：成员在实例类里已登记，缺的是**符号**）；③ 对象访问 `b.intValue = 2` Sema 过、符号算成 `Box_int__intValue`，链接期 `undefined reference`（★ 两条路径对同一实体符号名**不同源**，与 B45/B22 同坑型）。clang 对拍：类外定义 + 读 + 写 rc=**52**，minicc rc=1。**已能用**：`static const int intValue = 5;` 类内初始化（常量折叠、无存储，读对拍 rc=5）；普通类的 `Counter::count = 10;` 读写均正常（tests/lang/test_basics_13）。修法顺序：先让 Parser 收 `TemplateId::name` 类外定义，再统一符号名口径 |

### 0.6 暂不开新战线（明写出来，免得"顺手加个功能"）

| 候选 | 为什么现在不做 |
|---|---|
| 主线 F 深水区（运算符重载 / lambda / 异常） | 各自是独立子系统（重写集 / 闭包转换 / LSDA），与当前两条主线都不共享地基；当前无教学刚需。★ **虚继承已升格**为 §0.2 主线 L 的批 L3 |
| `auto` 类型推导（P2） | 与 `template<auto V>`（NTTP 的 deduced 形参）同名不同物、易混；且要新开一层推导 |
| 移动语义 / 右值引用全套 | ★ **已并入 §0.2 主线 L 的批 L2**（与拷贝构造同属 rule of five；单独做会把 ABI 的账付两遍） |
| 并行 / 增量编译 / JIT / LTO | 超出"学习编译器理论"的项目定位（CLAUDE.md 最高优先级） |
| 除 ministl 外的第三方库适配 | 教学项目；ministl 双栖桩已足够 |

---

## 1. 主线 K：模板线收尾六项（下一条主线，理论密度最高）

**为什么单独立线**：这六项都是**标准有明确条文、clang 有现成答案**的语义缺口，
不是"再加个语法糖"。它们共享同一套地基（模板实参表 / 模式匹配 / 合一算法），
一批做完，模板这块才算封口；再往下就是语法面（§0.5）与深水区（§0.6）。

### K-1 别名模板的偏特化 / 显式特化 ⇒ **拒得更准**

| 字段 | 内容 |
|---|---|
| 理论点 | [temp.alias]/1：别名模板**不是新类型**，只有"解糖"没有"实例化" ⇒ **不存在**偏特化与显式特化；写了就是非法程序 |
| clang 参照 | `clang/lib/Parse/ParseDeclCXX.cpp:Parser::ParseUsingDeclaration`（`err_alias_declaration_specialization`，`%select{partial specialization\|explicit specialization\|explicit instantiation}`）；诊断定义在 `clang/include/clang/Basic/DiagnosticParseKinds.td:err_alias_declaration_specialization` |
| 现状（实测） | clang：`partial specialization of alias templates is not permitted` / `explicit specialization of alias templates is not permitted`；minicc：也拒，但文案是 parse 层的 `Expected '=' in using declaration` ⇒ **拒对了程序、拒错了话** |
| 落点 | `src/parse/parser.cpp` 的别名模板解析分支：识别"这是特化形态"⇒ 报 clang 同款文案（带 `<` 的位置） |
| 验收 | 负向用例 rc=1 且文案与 clang **逐字相同**；正例（普通别名模板）零漂移 |
| 产物 | tests/tmpl + docs/learn/55 |

### K-2 偏特化模式里的值位（待推导名形态）

| 字段 | 内容 |
|---|---|
| 理论点 | [temp.spec.partial]：偏特化的**模式**里每个位置都是"待绑定的模式" —— 类型位绑类型、**值位同样绑值**（`Box<int,N>` 里的 N 是个待推导名，不是常量） |
| clang 参照 | `clang/lib/Sema/SemaTemplate.cpp:Sema::CheckTemplatePartialSpecialization`（形态校验）；匹配侧与 `clang/lib/Sema/SemaTemplateDeduction.cpp:Sema::DeduceTemplateArguments` 同族 |
| 现状（实测） | ★ **常量值位已支持**（`Box<T,0>` 匹配并选中，docs/learn/34 §3.3 打的地基）；❌ **待推导名形态不匹配** —— `Box<int,N>` 报 `type pattern 'N' does not match non-type argument '3'` ⇒ **静默退回主模板** ⇒ 静默选错（clang 选偏特化） |
| 落点 | `src/sema/semantic_analyzer.cpp` 的偏特化候选匹配：值位模式要能被实参**反向绑定**（像类型位那样产出 `N := 3`） |
| 验收 | `Box<int,3>` 选中偏特化；与 clang 对拍（成员集不同 ⇒ 访问偏特化独有的成员必须成立） |
| 产物 | tests/tmpl + docs/learn/56 |

### K-3 `template<auto V>` 的偏特化

| 字段 | 内容 |
|---|---|
| 理论点 | [temp.param]/6 的 deduced 形参：**形参即类型**（形态参与匹配）⇒ `template<int V> struct K<V>` 里的 `V` 既是值也是形态 ⇒ 偏特化匹配要同时看"值相等"与"形态相等" |
| clang 参照 | `clang/lib/Sema/SemaTemplate.cpp:Sema::CheckTemplatePartialSpecialization` |
| 现状（实测） | clang：接受并**选中偏特化**；minicc：`type pattern 'V' does not match non-type argument '3'` ⇒ 退回主模板 ⇒ 访问偏特化独有成员报 `No member 'b' in class 'K_3Cint'` ⇒ **静默选错** |
| 落点 | 同 K-2（同一个匹配引擎的两处形态差异：`auto` 形参位要按"形态 + 值"两维比） |
| 验收 | `K<3>` 命中 `template<int V> struct K<V>`；`K<3L>` 不命中（形态不同，learn/35 已建立"形态即身份"） |
| 产物 | tests/tmpl + docs/learn/57 |

### K-4 模板模板形参：形参包 / 默认实参 / 嵌套（depth>1）

| 字段 | 内容 |
|---|---|
| 理论点 | [temp.param]/8（形参包）、[temp.arg.template]/2（模板模板实参的**逐位签名匹配**）、[temp.param]/4（嵌套模板模板形参） |
| clang 参照 | `clang/lib/Sema/SemaTemplate.cpp:Sema::CheckTemplateTemplateArgument`（learn/33 已对齐它的"逐位签名"口径） |
| 现状（实测） | ① **形参包** `template<class...> class Box` 与 `template<template<class...> class C>`：minicc parse 期拒（`Expected '>' after template parameters`），clang 全接受；② **默认实参** `template<template<class> class C = B1>` + `W<>`：minicc 报 `'W' is a class template; provide template arguments`，clang 接受；③ **嵌套 depth>1** `template<template<template<class> class> class C>`：minicc 已响亮拒收（文案自造），clang 接受 |
| 落点 | Parser 的模板形参表（形参包 + 嵌套）、Sema 的模板模板形参登记（默认实参）、`src/sema/semantic_analyzer.cpp` 的签名匹配（形参包位按"包"匹配） |
| 验收 | 三种写法 rc=0 与 clang 对拍；签名不匹配仍拒（learn/33 的 `ttpSignatureMismatch` 三条判据不受影响） |
| 产物 | tests/tmpl + docs/learn/58 |

### K-5 类外定义特化成员

| 字段 | 内容 |
|---|---|
| 理论点 | [temp.expl.spec]：显式特化的成员**在类外定义**时，名字里要带**特化后的实参表**（`void Box<int>::f()`），不是蓝图的名字 |
| clang 参照 | `clang/lib/Sema/SemaTemplate.cpp` 的特化处理；类外成员定义走 `clang/lib/Sema/SemaDeclCXX.cpp` |
| 现状（实测） | clang rc=0；minicc parse 期拒：`Expected ';' after global variable declaration`（把 `Box<int>::f` 当成变量声明解析） |
| 落点 | `src/parse/parser.cpp` 的全局声明分支（先判"类外成员定义"形态）+ `src/sema/semantic_analyzer.cpp` 的定义点登记（名字要取特化后的实例名） |
| 验收 | rc=0 与 clang 对拍；链接期符号与调用点一致（★ 承 B10/B22 的教训：**同一条语义判断不许写两处**） |
| 产物 | tests/tmpl + docs/learn/59 |

### K-6 函数模板的显式 NTTP 实参

| 字段 | 内容 |
|---|---|
| 理论点 | [temp.arg.nontype]/2 + [temp.explicit]：函数模板也能有 NTTP 形参，且实参可显式给出（`add<4>(1)`）；此时**推导不参与**，实参表直接来自书写 |
| clang 参照 | `clang/lib/Sema/SemaTemplateDeduction.cpp:Sema::DeduceTemplateArguments`（显式实参走另一条路：`Sema::ActOnTemplateId`） |
| 现状（实测） | minicc 响亮拒收，文案自造：`explicit non-type template argument '4' for function template 'add' is not supported yet (only class templates support non-type parameters)`；clang rc=0 |
| 落点 | Parser 的显式实参表（函数模板分支）+ Sema 的显式实参校验（形态/可表示性，判据复用 `Type::canRepresentValue`）+ mangling（`TnDa` 只在这里出现） |
| 验收 | rc=0 与 clang 对拍；**mangling 逐字符对齐**（learn/35 已建 12/12 的核对表，本项要补 `TnDa` 那一格） |
| 产物 | tests/tmpl + docs/learn/60 |

★ **六项的共同纪律**（每项开批时照抄）：
① 语义 oracle 先用 `clang++-18` 探针确认，**写用例前先验证程序本身合法**
（mi_04 / pp_01 / B24 三次把非法程序固化进基线的教训）；
② 负向用例文案与 clang **逐字相同**（红线 6）；
③ 判据**单点**（红线 3）；
④ 三绿收尾：`./build.sh` 0 警告 + `ctest --test-dir build-linux -j6` 全绿 +
`./logdiff.sh diff` 零漂移（红线 5）；有意的日志漂移**显式列出**再重刷基线；
⑤ 突变验证：每条新判据都要有"摘掉它 ⇒ 测试变红"的负向验证（红线 7）。

---

## 2. 既有主线的现状（存档；执行序见 §0）

## 主线 A：构造/析构（主体已完成 2026-10；剩一条延伸见 §0.1 批 0-1）

**理论点**
- Itanium ABI 构造变体：C1（complete，含虚基类）/ C2（base，子对象构造）/ C3（allocating，配 new）
- 成员初始化顺序 = **声明顺序**（与初始化列表书写顺序无关——经典陷阱）
- 构造三步：分配 → vptr 安装 → 成员按序初始化；析构逆序 + 虚析构的 deleting destructor（D0/D1）
- 隐式默认构造/复制构造的生成条件（Sema 层）

**参照**
- `clang/lib/CodeGen/CGClass.cpp`：`EmitConstructorCall`、`InitializeVTablePtr`
- `clang/lib/Sema/SemaDeclCXX.cpp`：隐式特殊成员函数生成
- 本项目现有基础：`NewExpr.constructorArgs` 已存在（只缺真正的 ctor 声明与调用）

**任务分解**
1. AST/Parser：识别"与类同名的方法"为 ctor、`~名字` 为 dtor；初始化列表 `: a(x), b(y)`
2. Sema：无 ctor 时生成隐式默认 ctor；成员初始化列表排序校验（警告乱序）
3. CodeGen：ctor 发射 C2 变体（vptr 安装 + 成员初始化）；`new T(args)` → malloc + C3/C1 调用；`delete` → D1 + free
4. 虚析构：基类指针 delete 派生对象走 vtable[0]

**验收/产物**：tests/test_ctor_01..NN（含初始化顺序陷阱用例、多态 delete 用例）+ docs/learn/08

**遗留缺口（★ 静默算错，响亮拒收反而更好）** ⇒ ✅ **已收口（§0.1 批 0-1，docs/learn/57）**：
`S x = f();`（函数返回**类对象**）的初始化式被**丢弃** —— 对象退化成默认构造，
运行期读到未初始化字段。此前**不报错**（编译全绿、结果错）。
根因：`visit(VarDeclStmt)` 的平凡拷贝分支只接 `Var`/`Member` 两种左值形态
（源码注释里写着"函数返回同类对象不涉及"），调用表达式落进"无初始化的类声明"。
修法 = **按值返回 + 拷贝省略**（sret 风格的返回缓冲 + 逐字节拷贝），
属主线 A 的延伸，**单独立批**（与嵌套类无关 —— 普通类同样中招）。
探针：`struct S{int v;}; S f(){S s; s.v=7; return s;} int main(){S x=f(); return x.v;}`
⇒ clang 7 / minicc **0**（字段没被拷过去）⇒ **修后 rc=7，与 clang 一致**。

## ✅ 主线 B：自动链接出可执行文件（已完成 2026-09-03）

**实际落地方案**（摸底后调整，见 docs/learn/15）：不调用系统 `ld`，
而是自研教学链接器 `src/linker.cpp`（~700 行），借助系统 `as` 产出 .o 后
自行完成 读 .o → 合并节 → 布局 → 符号决议 → 重定位回填 → 写非 PIE 可执行 ELF。
内置 `_start`（call main + exit_group syscall）与 64KB bump 版 malloc/free，
不依赖系统 ld / crt / libc。`-S` 保留只吐汇编。
产物：执行类用例一条命令直出二进制运行（退出码与 clang oracle 一致）+
docs/learn/15-linker-elf-and-mini-ld.md（ROADMAP 原定编号 09，
因 09..14 已被其他主题占用，顺延为 15）。

**理论点**
- 编译流水线全貌：.s → as → .o → ld → ELF；`_start`(crt1.o) → __libc_start_main → main
- crt 文件链：Scrt1.o / crti.o / crtn.o 的 init/fini 段作用；-lc 与动态链接器 /lib64/ld-linux
- 静态 vs 动态链接；`gcc -v` 观察真实链接行

**参照**
- `clang/lib/Driver/ToolChains/Linux.cpp`：链接行构造算法（crt 选择、搜索路径）
- 本项目 Phase 6 目前只打印提示命令

**任务分解**
1. minicc 默认产出可执行文件（fork/exec 调用系统 as+ld 或直接 cc），`-S` 保留只吐汇编
2. 链接行最小实现：`crt1.o crti.o <obj> -lc crtn.o`（从 `gcc -print-file-name=` 动态取路径，勿写死）
3. 错误透传：链接失败时原样展示 ld 报错

**验收/产物**：现有执行类用例（tmpl 14/15/17/19、pp 01..03）一条命令直出二进制并运行 + docs/learn/09

## ✅ 主线 G：多继承布局（已完成 2026-09-09，见 docs/learn/17）

**落地内容**：Itanium ABI primary base（第一个**多态**基类恒占 offset 0，
全非多态时首个基类视作 primary）、次表 thunk 覆写（thunkAdjust = -base.offset）、
size/align 分离（新增 `alignOf()`，类类型 align = 成员 align 递归 max）、
嵌套类字段内联子对象（Sema 字段 `resolveType` + CodeGen `leaq` 折叠 +
ctor 初始化列表嵌套构造调用）。
产物：tests/mi/test_mi_01..07 + docs/learn/17-multiple-inheritance-layout.md。

**登记待办（既有失败，非本轮引入）**

| 项 | 现状 | 修复方向 |
|---|---|---|
| mi_03 | lexer 不支持 `?:` 三元运算符，COMPILE_FAIL | 主线 C 顺带做（Lexer+Parser+Sema+CodeGen 四层） |
| ~~mi_04~~ | ✅ **已消**：原本的 `Q_f` LINK ERROR 是 B20 缺陷 b（次表槽被重造名字），不是"菱形没被拒" | 菱形在标准下**合法**（clang rc=0）；正例见 tests/mi/test_mi_12 |
| ~~B20 缺陷 c~~ | ✅ **已消**（2026-10-08）：槽位身份补上形参类型链（`VTableEntry::signature`） | 与 **B22** 同轮完成（"身份 = 名字 + 形参类型"四处落点收口），见 docs/BUGS.md；正例 tests/mi/test_mi_13 + 单测 `MemberIdentity.VirtualCallOnPointerStaysVirtual` |
| ~~槽位名靠字符串拼~~ | ✅ **已消**（2026-11-02，Stage 3 批 5）：vtable 槽改挂 `shared_ptr<FunctionDecl>` 句柄，符号名的唯一定名点是 `registerFunction` | 派生类覆写时**换句柄**即可，符号不可能与定义点漂移；★ 修掉 B45（同一方法两个符号 ⇒ 链接期 undefined reference）与 B46（析构槽靠符号子串判定 ⇒ `my_dtor_helper` 被误认成析构 ⇒ 静默少调一次析构）；见 docs/learn/54 |

**P2 架构观察（只记录，暂不动手）**

1. `decl->fields` 与 `classLayout.fields` 双清单 + 末尾整体回填
   （semantic_analyzer.cpp:891）；clang 是一次成型不可变 ASTRecordLayout
2. 成员查找不穿透继承链：`obj->get()` 在 `D*` 上查不到 `P::get`
3. ~~vtable 覆写靠字符串剥/拼类名前缀匹配符号名~~ → **已全消**（2026-11-02）：
   B20/B22 先把"命名规则"与"槽位身份"收口到单点
   （`memberMethodSymbolName` + `paramTypeChain`/`VTableEntry::signature`）；
   Stage 3 批 5 再把**槽里的字符串换成声明句柄**（`VTableEntry::method`），
   符号由 `vtableEntrySymbol()` 从句柄取 ⇒ 槽、定义点、调用点**三者同源**
4. **内置 bump malloc 不做对齐（待修）**：`new T` 的堆地址对齐保证在真实
   世界里由 operator new 契约提供（[new.delete.single]，x86-64 恒 16B 对齐；
   过对齐类型走 `operator new(size, align_val_t)`，clang 参照
   CGExprCXX.cpp::EmitCXXNewExpr 的 getNewAlignment()）。minicc 的
   linker.cpp:319 注入 malloc 是 `heapPtr + size` 裸推进——连续 new 多个
   小对象后，后续对象首地址可能不满足类型 align，alignOf 的布局计算在堆上
   不再成立。现有 mi 测试每例只 new 一个对象故未踩雷。修复方向：推进处
   `size = alignUp(size,16)`（add $15 / and $-16，3 条指令），并补 mi_08
   连续 new 两个小对象验证地址对齐

## ✅ 类模板特化（已完成 2026-09-14，见 docs/learn/19）

**落地内容**：`template<class T, class U = void>` 默认模板实参（使用点补全 + 空洞检查）、
`template<class T> class Box<T*, T>` 偏特化（复用 `TemplateDeducer::deducePair` 跑合一）、
`template<> class Box<int*, int>` 全特化（逐位类型相等）、`struct` 模板体；
择优顺序 ①全特化 → ②偏特化 → ③主模板补默认实参。
安装点：`SemanticAnalyzer::selectClassTemplate` + `m_partialSpecs`/`m_explicitSpecs` 两张注册表，
实例名与 mangling 一律取**使用点实参**。测试 test_tmpl_27..32 + ctest `PartialSpec.*` 4 例。

**未做（各自独立可接手）**
- **`[temp.class.order]` 偏序裁决**：多个偏特化同时匹配时应"更特化者胜"，
  现在取先注册者并打印结论。算法与 S6 函数模板偏序同族，复用现成引擎即可，
  缺的是候选集构造与歧义诊断 → 可作为 S6 的收尾任务。
- **NTTP 特化模式** `template<int N> class Buf<N>` / `Box<int, N>`：Parser 直接报错。
- **类外定义特化成员**、**函数模板特化**、**特化体的延迟匹配**（现在要求先声明后使用）。

## ✅ 第一/第二梯队（已完成 2026-09-14，见 docs/learn/24..28）

来源：对 `/root/cppproject/my-test/cpp/src/test/template` 那批模板用例做能力盘点后
排出的两项待补清单。

**第一梯队**
- ⑨ cv 限定位置修正 —— `const int*` = Pointer(Const(Int))，见 docs/learn/23
- 类内类型别名 `using X = T;` / `typedef T X;`（三个使用点）—— docs/learn/24
- 依赖类型名 `typename T::type`（+ `void_t<typename T::type>` 探测）—— docs/learn/25

**第二梯队**
- 别名模板 `template<class T> using Vec = MyPtr<T>;`（解糖而非实例化；三处解糖点；
  顺带补齐类模板 id 结构合一 + 实例"出身"记录）—— docs/learn/27
- ADL + 限定名查找 —— docs/learn/26
- CTAD + 推导指引（`MyPtr m(7);` / `Two(int) -> Two<int,int>;`）—— docs/learn/28

**未做（各自独立可接手）**
- `auto m = MyPtr(7);`（纯右值 CTAD）、拷贝推导 `MyPtr m = other;`（需先有拷贝语义）、
  聚合推导、指引参与重载决议、CTAD 用于 `new` / 函数返回类型 —— 见 docs/learn/28 §5 边界表。
- `std::enable_if_t`：需要**类型级条件选择**（别名底层类型里表达 `cond ? X : Y`）。
- 别名模板偏特化、别名模板作模板模板实参。
- ⑧ 一元 `*` 解引用（`return *p;` 不解析）→ ④ [stmt.ambig] 完整裁决 → ⑥ 后置 const。

## ✅ 实参绑定与名字可见性批（已完成 2026-10，见 docs/learn/36）

**来源**：一次"非模板调用在哪里做引用绑定检查"的反查 —— 答案是**哪里都没有**，
顺着查出的五个缺陷（BUGS.md B21 / B24 / B25 / B26 / B27）：

| 缺陷 | 一句话 | 性质 |
|---|---|---|
| B26 | 引用绑定判据只写在模板推导里 | `const T&` 拒右值（拒收合法程序）+ `int&&` 收左值（接受非法程序） |
| B24 | 成员方法的**名字隐藏**失效 | 接受非法程序（`d.f(2)` 查到基类去） |
| B25 | 成员调用个数不符无人报错 | 接受非法程序 / 报错落在链接器 |
| B27 | 无可行候选静默退回候选集首个 | **静默算错** |
| B21 | 限定名访问成员数据（`S::v` / `obj.Q::m`） | 拒收合法程序（语义层无通路 + 语法层不认） |

**落地内容**：`referenceBindsValueCategory`（判据单点，两个调用点共用；
值类别模型补上 `*p` / `v[i]`）、`inferCall` 的"查到名字就下结论"
（个数诊断与 clang 逐字相同）、`pickBestByArgs` 删掉"退回首个"、
`resolveQualifiedField` + **偏移回填**（`VarExpr`/`MemberExpr::resolvedFieldOffset`）。

**未做（各自独立可接手）**：限定名调用**成员函数** `d.Base::f(2)`、
`using Base::f;` 拉回被隐藏的名字、`v[i]` 的值类别按 `at()` 返回类型判定、
派生类到基类的引用绑定 `Base& b = d;`、转换等级排序 [overload.icp]（主线 D）——
完整边界表见 docs/learn/36 §7。

## 主线 C：控制流补全（P2，KwFor token 已留坑）

**理论点**：结构化控制的 CFG 降级（for → 条件块 + 回边）；break/continue 的标签栈语义；switch 的跳转表 vs if 链决策
**参照**：`clang/lib/Sema/SemaJump.cpp`；LLVM Kaleidoscope 第 5 章
**任务**：ForStmt/SwitchStmt/Break/Continue AST 节点 → sema 标签栈校验（break 在循环外报错）→ codegen 标签
**验收/产物**：tests/test_flow_01..NN + docs/learn/10

**✅ 首批已完成（2026-10，docs/learn/38）**：for（声明式/表达式式/空 init）、
break、continue、三元 ?:（含短路语义）。Sema 循环深度栈（m_loopDepth，
报错文案与 clang 逐字相同）；CodeGen 五标签降级 + 循环上下文栈
（continue 落增量步——`for(;;)` 不死循环的关键）；for 头局部放宽
「赋值是语句」的边界（init/incr 两格收 StmtPtr）。
**✅ 二批已完成（2026-10，docs/learn/41）**：switch / case / default、do-while、
逗号表达式。Sema `m_switchDepth` 让 break 在 switch 内合法（文案至此名副其实）、
`m_caseValueSets` 栈保证 case 值常量且不重（文案与 clang 逐字同）；
CodeGen switch 降级成比较链（逐条 cmp-je）、do-while 体先于条件、continue 落条件式；
逗号表达式纯字面量在常量折叠里消除。
**剩余**：区间 for、赋值表达式化（⇒ 已降级到 §0.5 语法面欠账）。

## 主线 D：常量折叠 / constexpr —— ✅ 首批 2026-10（learn/39）/ 二批 2026-10（learn/40）

**理论点**：编译期求值 = 解释器（部分求值/抽象解释入门）；常量传播与折叠代数规则；constexpr 的"必须可折叠"约束
**参照**：`clang/lib/AST/ExprConstant.cpp`（递归求值器）；LLVM InstCombine 折叠表
**任务**：sema 层折叠常量二元/一元表达式（日志展示折叠前后）；`constexpr` 关键字最小语义（初始化式必须可折叠）
**验收/产物**：tests/test_const_01..NN + docs/learn/11

> **与 NTTP 的接口（已打通）**：NTTP 的实参解析原先只认字面量与一元负号
> （`Buf<4>` / `Buf<-3>`，见 `Parser::parseTemplateArgumentList`）。
> ★ 主线 D 首批已把该处换成「解析完整常量表达式 → 折叠求值」，
> 于是 `Buf<2+2>`、`Buf<N*2>`（依赖前面的 NTTP）随之打通。
> 这是主线 D 最自然的第一个消费者。
>
> ★ **更新（NTTP 类型域扩展那一批，`docs/learn/35`）**：接口的**另一半已经补齐** ——
> 形参与实参的**类型域**不再局限于 `int`：
>
> | 能力 | 状态 |
> |---|---|
> | 形参整型家族 `unsigned` / `long` / `short` / `char` / 多关键字写法 | ✅ `tests/tmpl/test_tmpl_61` |
> | 实参字面量进制与后缀 `4L` / `4u` / `0x10` / `0b101` / `010` / `1'000` | ✅ `test_tmpl_62` |
> | 字符字面量 `'a'` / `'\n'` / `'ab'`（[lex.ccon]） | ✅ `test_tmpl_63` |
> | 值位整型转换 [temp.arg.nontype]/1（`Flag<1>` / `A<4L>`，**回归 B17**） | ✅ `test_tmpl_64` |
> | 窄化拒绝（`F<2>` / `U<-1>` / `D<300>`，文案与 clang 逐字同） | ✅ `test_tmpl_65/66/67` |
> | `template<auto V>`（类型由实参反推，[temp.param]/6） | ✅ `test_tmpl_68` |
> | **任意常量表达式** `Buf<2+2>` | ✅ `test_tmpl_74/75`（主线 D 首批，docs/learn/39） |
> | `Buf<k>`（const/constexpr 变量作实参） | ✅ `test_tmpl_76/77`（主线 D 二批，docs/learn/40） |
>
> ★ **已兑现（主线 D 首批，docs/learn/39）**：字面量 fast path 逐字节保留
> （仅当字面量后紧跟运算符时回退解析完整常量表达式），`TemplateArg` 加
> `valueExpr` 载荷，求值发生在【算缓存键之前】的归一预处理 —— 下游
> （形态归一 / 可表示性检查 / 缓存键 / mangling）确实一行没动。
> 剩余：constexpr **函数**（需可解释器的求值器）、`if constexpr`、浮点折叠
> ⇒ 已降级到 §0.5 语法面欠账。
> mangling 的 `TnDa`（`<template-param-decl>`，只用于**函数**模板的 `auto` NTTP）
> 仍未实现 —— 函数模板的显式 NTTP 实参目前直接报
> `explicit non-type template argument … for function template … is not supported yet`，
> 故没有写死代码。★ 该项已排进 **§1 K-6**（连同 `TnDa` 那一格 mangling 核对）。

## 主线 E：数组 / enum / namespace —— ✅ 主体已完成（数组 2026-10 learn/42；enum/namespace 2026-09 learn/08）

**理论点**：数组类型与指针退化（array-to-pointer decay）；enum 的底层类型；namespace 的限定名查找与 using 指令
**任务**：Type 增加 Array 种类 + 下标表达式；EnumDecl；NamespaceDecl + `::` 限定查找
**验收/产物**：tests/test_misc_01..NN + docs/learn/12

> **与 NTTP 的接口（已打通）**：NTTP 最经典的用法就是数组长度
> `template<int N> class Buf { int data[N]; }`。
> ★ **卡点已消除**（docs/learn/42）：`TypeKind::Array` 已落地
> （持 elementType / arraySize / arraySizeExpr，`sizeInBytes()` 由位宽推导），
> Parser 的 `parseArrayDeclaratorSuffix` 把 `[ expr ]` 挂到局部变量 / 全局变量 / 类成员字段
> 三处声明点，Sema 经常量折叠器把 `arraySizeExpr` 求值为正整数，
> CodeGen 局部数组栈分配 + 零初始化、全局数组 `.data` 节发 `.zero`，
> 数组名向首元素地址退化（array-to-pointer decay）。
> **剩余**：`T[N]` **数组类型偏特化**（需给 `TypeKind::Array` 开偏特化路径）⇒ 已降级到 §0.5。

## 主线 F（选做，深水区 ⇒ 2026-11-02 明确"暂不开新战线"，见 §0.6）

| 特性 | 理论点 | 参照 |
|---|---|---|
| 运算符重载 | 重写集（rewrite）vs 真正重载；成员/非成员形式 | SemaOverload.cpp |
| lambda | 闭包转换（closure conversion）：匿名类 + operator() + 捕获 | SemaLambda.cpp |
| 异常 | Itanium EH ABI：personality 函数、LSDA、zero-cost 展开 | libunwind + CGException.cpp |
| 虚继承 | 虚基类指针 vbptr、菱形继承布局 | CGRecordLayoutBuilder |

---

## 主线 H：decltype / SFINAE（编译期类型查询）—— ✅ 已完成（2026-09-14）

> **落地结果**：文档 `docs/learn/20-decltype-and-sfinae.md`（decltype + SFINAE）
> 与 `docs/learn/21-partial-ordering.md`（偏序裁决）；
> 测试 `tests/tmpl/test_tmpl_33..43` + `tests/unit/test_decltype_sfinae.cpp`
> 的 `Decltype.*` / `Sfinae.*` / `PartialOrder.*` 三套件（ctest 145/145）。
> 下方原始规划保留，末尾附「实际完成 / 未做」对照。



**为什么单独立线**：这不是"再补一个语法糖"，而是给编译器加一个**「表达式 → 类型」的求值子系统**。
它同时是主线 D（常量折叠/constexpr）的接口——两者都是"编译期求值"，共享同一套 AST 遍历。

**现状**：`decltype` 在 `src/` `include/` 里**零出现**，词法阶段就没有该关键字。
重载决议里的**软失败机制已具备**（`semantic_analyzer.cpp:2144`：候选推导失败仅 `candidate rejected`，循环继续；
全部失败才 `error`）——这正是 SFINAE 的引擎。缺的是**在源码里表达条件**的能力。

**落地内容（已做）**
- `decltype(expr)`：新增表达式求值入口 `inferDecltype`，复用既有 `inferType`，返回 TypePtr
- SFINAE 触发条件：推导失败即移除候选（复用既有软失败路径），不新增报错
- `template<typename T, typename = void>`：无名形参 + 默认值
- 尾置返回类型 `auto f() -> T`：返回类型位置接受 `->` 后的类型
- 最小 `std` 垫片：`void_t` / `false_type` / `true_type` / `declval` / `enable_if_t` / `decay_t`

**理论点**
- `decltype` 的两套规则：`decltype(e)` 与 `decltype((e))` 的差异（[dcl.type.decltype]）
  —— 未加括号的 id-expression 取**声明类型**，加括号取**值类别推导类型**
- SFINAE（[temp.deduct]/8）：**推导失败不是错误**（immediate context 内），
  这是"合一算法失败态"的正面表达 —— 与本项目主线「实参推导≈合一算法」直接呼应
- `void_t` 探测惯例（[temp.deduct]/8 的 CWG 1558 修正）：别名模板实参替换失败**也**是软失败
- 尾置返回类型与 SFINAE 的配合：返回类型参与替换 → 失败即移除候选

**参照**
- `clang/lib/Sema/SemaExprCXX.cpp` → `BuildDecltypeType` / `Sema::ActOnDecltypeExpression`
- `clang/lib/Sema/SemaTemplateDeduction.cpp` → SFINAE 的 `TDK_ImmediateContext` 判定
- `clang/lib/Sema/SemaType.cpp` → 尾置返回类型的 `ActOnFunctionDeclarator` 分支

**任务分解**
1. 词法 + Parser：`decltype` 关键字、`decltype(expr)` 类型节点
2. Sema：`inferDecltype` —— 求表达式类型，区分加括号/不加括号两套规则
3. Parser：尾置返回类型（`->` 分支接入函数声明解析）
4. Parser：无名形参 + 默认值 `typename = void`
5. std 垫片头文件 + `::value` 静态成员访问
6. 测试 `tests/decl/test_decltype_NN.cpp` + `tests/tmpl/test_tmpl_33_sfinae_*.cpp`
7. 文档 `docs/learn/20-decltype-and-sfinae.md`

**验收**：`is_range<decltype(numbers)>::value == 1` 且 `is_range<decltype(1)>::value == 0`；
SFINAE 探测不命中时**静默回退**而非报错；与 clang oracle 对拍一致。

**依赖**：模板管线（✅ 已完成）→ 本线 → 主线 D（常量折叠）可复用求值框架。

### 实际完成 / 未做对照

| 规划项 | 状态 | 说明 |
|---|---|---|
| `decltype(expr)` 求值 | ✅ | `SemanticAnalyzer::evaluateDecltype`；两套规则齐备 |
| `decltype` 依赖上下文延迟求值 | ✅ | `TypeKind::Decltype` 节点 + `substituteType` Case 1.5 两段式 |
| SFINAE 软失败 | ✅ | 新增 `SubstitutionFailure` 异常类型，与真错误显式区分 |
| `void_t` 探测惯例 | ✅ | `resolveType` + `TemplateDeducer::reducePattern` 按名识别归约 |
| `declval` | ✅ | `inferCall` 内建分支，按名识别给出 `T&&` |
| `false_type` / `true_type` | ✅ | `registerBuiltins` 内建注入（含 `value` 静态常量） |
| 无名形参 `typename = void` | ✅ | 合成名 `$unnamedN` |
| **偏序裁决**（原属 learn/19 遗留） | ✅ | **超额完成**：本线顺带把 `[temp.class.order]` 补全，见 learn/21 |
| 引用结构匹配修正 | ✅ | 顺带修 bug：此前 `Probe<int>` 会错误匹配 `Probe<T&>` |
| 尾置返回类型 `auto f() -> T` | ⚠️ 部分 | 解析可用，但未系统验证；见 `test_tmpl_12_func_forms` |
| `enable_if_t` / `decay_t` | ❌ 未做 | 别名模板缺口（Parser 不支持 `using X = Y;`），故 `operator|` 那半边仍不通 |
| 函数默认实参 | ❌ 未做 | Parser 不支持 `void f(int x = 0)`，enable_if 惯用法暂时写不出 |
| 函数形参里的 decltype 依赖表达式 | ❌ 未做 | `f(T t, decltype(t.begin())* g)` 推导期不会把 `t` 绑定到实参类型 |

**验收对拍**：`is_range<decltype(numbers)>::value == 1` 且 `is_range<decltype(1)>::value == 0` ✅
（`tests/tmpl/test_tmpl_39_is_range_demo.cpp`，退出码与 clang 一致）。

---

## 主线 I：工程化演进——Parser 消歧机制 + 日志/回滚收口（生产方式渐进）

> 定位：**不改语言特性，改机制质量**。上述主线都在"加功能"，本条主线回答的问题是
> "同样的功能，生产编译器是怎么写的"——逐条把试探/回滚/日志这些**机制层偷懒**
> 换成 clang 同款的工程惯例。每一项都已在 BUGS.md 登记（附 clang 对照与正确写法），
> 此处排期与验收。

**背景**：[stmt.ambig] 两轮修复（B16/B21/655369a）确立了"语法期推迟 + Sema 裁决"的
正确分层，但落地机制有两处欠账：消歧判据纯靠"紧跟 token"启发式（**B31**），
试探回滚只救 `m_pos` 一个维度、异常当控制流、日志散点直写 cout（**B32**）。

| # | 任务 | 对应 | 修法要点（生产惯例） | 验收 |
|---|---|---|---|---|
| 1 ✅ | 模板-id 消歧引入只读模板名登记表 | [B31](BUGS.md#b31-模板-id-试探把-abc-误判为模板调用拒收合法程序) | Parser 构造时前向扫 token 流建"名字→是否模板"只读登记表（类/别名/函数模板、推导指引、成员模板、模板模板形参 + Sema 内建 declval 种子），消歧第一层闸 = 查表；查不到不试探直接按比较解析；查询面只到名字种类，不做方法 lookup，不打破 Sema 分层 | `a<b>(c)` 全变量比较链 rc=0 且与 clang 对拍（tests/lang/test_basics_20）；既有 150 份基线零漂移；`>` 不入 `isExprContinuation`（docs/learn/46） |
| 2 ✅ | 试探-回滚升级为 RAII 存档点 + 日志收口 | [B32](BUGS.md#b32-模板-id-试探回滚只撤-m_pos不撤日志幽灵-parsetarg-行) | ① `TokenCheckpoint`（构造快照全维度/析构回卷/`commit()` 确认），取代 try/catch 与裸 `m_pos = saved`——新状态维度进快照是编译期强制；② 全部 `[parse:targ]`/`[parse]` 打点收进 `Parser::logParse(...)` 单一出口，配 `m_quietDepth` 静默开关（试探期日志缓冲/抑制） | `a < Box > c;` 日志无幽灵行；基线零漂移；`parseIntLiteral` 刻意不打日志约定不破 |
| 3 ✅ | 异常退出试探路径（顺带回卷语义修对） | B31 附带 | `a < b > c` 是常见形态不是异常情况；catch `std::exception` 全集会吞掉试探内部的真 bug 并静默降级——换 TokenCheckpoint 后异常只用于"真错误"，且析构保证回卷 | 故意在试探内制造 logic_error ⇒ 响亮报错而非静默当比较 |
| 4 ✅ | 个人阅读注释出源码 → **全项目注释对齐「四段式」标准** | 代码审查（非 bug） | ① 13 处 `// mrd` 按先例提炼进 `docs/NOTES-阅读笔记.md`（69 处 `// wangyang` 同款处置），源码注释只讲 why 不讲 what；② 体内超预算块 10 块瘦身到 0（纯机制内容搬进对应 `docs/learn/NN`，源码只留指针）；③ 76 条 clang 锚点统一成「`clang/lib/Xxx/Xxx.cpp:Symbol::method`」并逐条在本地语料 grep 三分类（✓74 / ⚠2 / ✗0，已修 19 条真错与 6 处路径拼写）；④ 标准变成机器断言：`check-comment-style.sh`（判据①②③④）+ `verify-comment-mutations.sh`（每条判据"能抓到 + 放松后不报"两次实测） | 源码 grep 无 `// mrd`；NOTES 新增 §七；体内超预算块 = 0；守卫脚本 0 违规；突变验证 8/8；ctest **376/376** + logdiff 零漂移（160 集成用例逐字节一致）；docs/learn/50 |
| 5 ✅ | **Stage 1**：可见性裁决下沉 Sema（红线 1 改写：语法期零语义分层 → 语义裁决权单一） | [B37](BUGS.md#b37-裸类型名声明的可见性无人裁决非法程序静默通过判据答错了问题) | 裸名 `S;` 的"可见吗"改由 Sema 的 `lookupVisibleType` 回答（类作用域 → 命名空间链逐级外层 → 全局，判据单点）；Parser 只给候选、名字带进 AST（`EmptyStmt::typeName`）；登记表降级为候选过滤器 | `namespace N{struct S{}}` 全局裸 `S;` ⇒ rc=1 `use of undeclared identifier 'S'`（与 clang 逐字，含列号）；tests/lang/test_basics_25..27 + tests/unit/test_name_visibility.cpp（7 例）；docs/learn/48 |
| 6 ✅ | **Stage 2**：作用域即身份（模板/命名空间成员的名字带上作用域）+ 登记表退场一处 | [B38](BUGS.md#b38-作用域不是名字身份的一部分限定名模板绑错同名模板撞实例嵌套命名空间丢外层) | 前缀化单点改用 `m_currentNamespace`（完整路径）；模板按作用域注册（注册键/实例名/缓存键/mangling 全部派生）；限定名不再"剥末段查全局蓝图"，查不到即报错（与 clang 逐字）；Sema 侧 `classifyQualified` 消费点删除 | `N::B<int>` 与 `M::B<int>` 是两个实例；`A::B::f()` rc=0；`N::B<int>`（N 里没有 B）⇒ rc=1 `no template named 'B' in namespace 'N'`；tests/lang/test_basics_28..29 + tests/unit/test_scope_qualified_names.cpp（5 例，突变验证 4 条）；docs/learn/49 |
| 7 ✅ | **Stage 3**：边解析边 `ActOn*` 登记（clang 的 Actions 模式）+ 登记表整体退场（含 value 位） | 路线终点 | Parser 通过窄的只读接口向 Sema 提问（`Parser.h:639` 的 `Sema &Actions;` + `Parser.cpp:1696` 的 `Actions.ClassifyName(...)`）；"名字是不是模板"由活符号表回答，语法试探（`isTemplateArgumentList` + `RevertingTentativeParsingAction`）只做未声明名的兜底 | ★ **已由批 1~5 全部落地**（批 1 活表 / 批 2+3 切表与 `NameRegistry` 退场 / 批 4 嵌套类 / 批 5 vtable 句柄）：`a<b>(c)` 由 Sema 判定（变量遮蔽）而非登记表近似；`unknown<x>(y)` 按 C++20 当 template-id（clang：报 undeclared 'x'）；登记表类整体删除 |
| 7-1 ✅ | **Stage 3 批 1**：活作用域表 + Actions 句柄 + 登记点铺满（**行为中立**） | docs/learn/51 | 新模块 `include/name_scope.h`（`ScopeKind`/`ScopeBit` 跨域契约）+ `src/sema/parse_scope.h/.cpp`（活链 + 持久上下文）；Sema 持有表并开六条窄接口；Parser 持 `SemanticAnalyzer*`（前向声明、空句柄空转）并铺 11 类登记点；★ 模板形参作用域对名字登记**透明**；★ 可见性（活链）与限定可达（持久上下文）分两张结构 | build 0 警告；ctest 376 → **388**；**160 份集成日志逐字节零漂移**（消歧点仍读旧表 ⇒ 行为中立）；tests/unit/test_parse_scope.cpp（12 例）；docs/learn/51 + specs/designs |
| 7-2 ✅ | **Stage 3 批 2+3（合并）**：value 位落地 + C++20 `UndeclaredTemplate` 规则 + 三个消歧点切表 + `NameRegistry` 整类删除 | `SemaDecl.cpp:995-1003` + B31/B37 的收口 | ① 三个消歧点（语句层裸名判定 / 语句层模板 id 链闸 / 表达式模板闸）改问活作用域表；② 名字查不到且下一个 token 是 `<` ⇒ 按 C++20 假定它是模板名（复核仍在试探实参表那一步）；③ **value 位不再是占位** —— "是不是值"参与语句层分流（变量遮蔽同名类型 ⇒ `S;` 是表达式，clang 同）；④ `NameRegistry` 三文件（头/实现/单测）整类删除，Parser 自带 Sema（clang `Sema &Actions` 是构造前提） | 登记表类删除；`unknown<int>(y)` ⇒ rc=1 `use of undeclared identifier 'y'`（与 clang 逐字**含列号**）；裸 `q;` ⇒ 同款文案（旧：Undefined variable）；`Box;`（可见的模板名）⇒ rc=0（**修掉拒收合法程序**）；tests/lang/test_basics_30..31 + tests/unit/test_parse_scope.cpp（16 例）；★ **有意漂移 2 处**（basics_23/25：遮蔽终于在 Parser 层可见）；docs/learn/52 |
| 7-3 ✅ | **Stage 3 批 4**：嵌套类（用户拍板：用同一张作用域链的通用查询解决，**不做特判**） | 用户原始问题（`class A{ B; }` 与全局 `B`） | 嵌套类登记为外层类作用域的成员（登记名带作用域 `A::B`）；类作用域从"一张别名表"升级成**一条链**（类自身 → 别名 → 嵌套类 → 外层类）；查找顺序改为 **类作用域 → 命名空间链 → 全局**（由内向外）；构造函数符号改由 Sema 选定并回填（CodeGen 不再硬拼） | `A::B` 与全局 `B` 并存不串；`A::B` 限定名可达；rc=0 与 clang 对拍；tests/lang/test_basics_32..33 + tests/unit/test_nested_class.cpp（7 例，突变验证 5/5）；docs/learn/53 + specs/designs |
| 7-4 ✅ | **Stage 3 批 5**：vtable 槽 → `FuncDeclPtr` 句柄（主线 G 的第一笔债） | B20/B22 的根因（槽里放的是**字符串符号**，规则在多处各写一遍） | 虚表槽存**声明句柄**而非符号串 ⇒ 符号名由唯一的定名函数产出（`registerFunction`）；CodeGen 只发句柄给出的符号（`vtableEntrySymbol`）；三个填槽落点只换句柄、**不算符号**；析构槽改看声明名（不再猜符号子串） | ★ 修掉 **B45**（嵌套类作虚函数重载的形参 ⇒ 槽与定义点两个符号 ⇒ 链接期 undefined reference）与 **B46**（名字含 "dtor" 的普通虚函数被误认成析构 ⇒ 静默少调一次析构）；164 份既有集成日志**逐字节零漂移**；ctest 390 → **396**；tests/lang/test_basics_34 + tests/unit/test_vtable_handle.cpp（6 例，突变验证 5/5）；docs/learn/54 + specs/designs |
| 7-5 ✅ | 实例化步骤 5.8：克隆嵌套类（类模板里的嵌套类） | docs/learn/53 §7 边界 1 | 类模板实例化时把蓝图的嵌套类克隆进实例（字段/方法随形参替换），登记名 `Box_int::Inner` | ✅ **已完成（2026-11-03，§0.1 批 0-2）**：实例化新增步骤 5.8（`cloneNestedClass`：字段/方法/static/别名/成员模板随形参替换，嵌套类递归克隆）；★ 登记名**不在克隆处拼** —— 克隆只交裸名，前缀化仍由 `processClassDecl` 统一做（判据单点）；★ 连带修 Pass 2/3 的扁平遍历 ⇒ 改递归原语 `forEachClassMethod`（否则嵌套类的方法不注册 ⇒ 链接期 undefined reference）；ctest 396 → **403**；167 份集成日志**逐字节零漂移**；tests/lang/test_basics_35..36 + tests/unit/test_nested_class_in_template.cpp（6 例）；docs/learn/56 + BUGS.md B47 |

**原则**：每项独立成批、三绿（build 0 警告 / ctest 全绿 / logdiff 零差异）再进下一项；
批次间互不阻塞，可与特性主线穿插。完成一条就在 BUGS.md 转 ✅ 并记回归用例。

---

## ✅ 主线 J：文档骨架标准（已完成 2026-11-02）

> 定位：**不改语言特性**，把散落的文档按"族 → 技能"归位、补齐骨架，
> 并把规范变成机器断言。口径由用户拍板：**补齐骨架、保留内容资产**（正文不重写）。
> ★ 与主线 I 的关系：主线 I 治**源码注释**，主线 J 治**文档骨架** —— 两套标准不互相套用。

| # | 任务 | 修法要点 | 验收 |
|---|---|---|---|
| 1 ✅ | **冲突裁决先行**（不先裁决就动手 = 返工） | 新建 `constraints/05-文档标准与冲突裁决.md`：三条原则（P1 项目级约束优先 / P2 一个族一个技能 / P3 保留资产）+ 14 条裁决 C1..C14，解决"tech-doc 不拆 spec+design" ⟷ "biz-dev-pipeline 拆两份"、"wiki-postmortem 要 frontmatter" ⟷ "BUGS.md 是单文件"等 | 裁决表逐条可查；后续改动按裁决执行 |
| 2 ✅ | **骨架规范成文** | `constraints/06-文档骨架规范.md`：8 个文档族各自的骨架（技术/开发/学习/复盘/端到端线/架构图）+ 头部三行（读者/审法/名词版本）+ 变更记录 | 规范本身 0 占位符（判据④豁免它） |
| 3 ✅ | **根目录与重名归位** | `2.md` → `docs/00-项目章程.md`（需求原文）；`docs/learn.md` → `docs/upstream/clang-stdlib-and-header-search.md`（**消解与 `docs/learn/` 目录重名**）；`docs/superpowers/specs/` → `docs/specs/legacy/`（归档 + 指针） | 全仓引用改指新路径；重名消失 |
| 4 ✅ | **各族补骨架**（保留正文资产） | 技术文档（business 28 份 + 专题 7 份）/ 开发文档（constraints + specs + designs + 归档类）/ 学习文档（01..50 三段式：定位与能力清单 + 真实版多做了什么 + 演进记录）/ 复盘文档（BUGS 38 条补 severity/status/related + PITFALLS + NOTES） | `check-doc-standard.sh` 0 违规 |
| 5 ✅ | **新增两类产物** | `docs/lines/`（line 技能：一条线 = 一条跑出来的端到端子流程，首批 3 条）；`docs/arch/`（archify：编译流水线 HTML + **可复现的 JSON 源**，图挂了能重生成） | archify validate 9/9（0 error / 0 warning）+ visual-check 四视口不溢出 |
| 6 ✅ | **规范变机器断言** | `check-doc-standard.sh`（7 条判据：①头部 ②骨架节 ③元数据 ④占位符 ⑤资产——⑤ 专门防"重写时丢内容"——⑥引用可达——管"文档说的和代码对不对"，实测一次抓出 38 处不可达引用——⑦契约变更点——管"spec/design 该不该存在"）+ `verify-doc-mutations.sh`（每条判据**两次实测**：引入违规必须红 + 放松判据必须绿） | 突变验证 26/26（判据⑦ 落地后 30/30）；守卫 0 违规 |
| 7 ✅ | **文档线收敛规则**（2026-11-02）：spec/design **仅在接口/契约变更时**才写 | 判据见 `docs/constraints/06-文档骨架规范.md` §2.0；每份 spec/design 必须声明「契约变更点」并被 `check-doc-standard.sh` 判据⑦机器检查（缺 ⇒ 违规） | 规则进约束（唯一权威）；判据⑦进守卫脚本 + 突变验证 |

★ **方法论沉淀**：**先裁决、再立规范、后建断言、最后才动文档** ——
断言建在动手之前，基线（初始违规数）才是可测的；反过来做，
"改好了没有"就变成了不可证伪的自我感觉。
★ **2026-11-02 追加一条**：**"重排"也算内容变更**——ROADMAP 这次按"执行序"重排，
历史内容**一段不删**（判据⑤ 资产），只是顺序与优先级变了。
理由：下个会话读 ROADMAP 是为了知道**下一批做什么**，不是为了考古。

---

## 约定（所有主线通用）

1. 遵循 CLAUDE.md 的交付三件套与改动顺序（README → Ast/Parser → Sema → 新模块 → CodeGen → tests → docs/learn）
2. 每条主线配 docs/learn/NN（编号接续 08 起）与同系列测试，回归红线不破
3. 语义拿 `clang++-18 -emit-llvm -S` / `-Xclang -ast-dump` 当 oracle
4. 动手前按 docs/prompt-template-deduction.md 的格式产出：文件清单 + EBNF + 算法伪代码，确认后实现
5. ★ **文档线收敛（2026-11-02）**：`docs/specs/` 与 `docs/designs/` **仅在接口/契约变更时才写**
   —— 判据与豁免通道见 `docs/constraints/06-文档骨架规范.md` §2.0；
   纯特性实现、纯 bug 修复、纯重构 ⇒ **只出 `docs/learn/NN`**（学习产物），
   不再顺手补两份流程文档。理由：本项目一轮主线动辄产出十几份文档，
   文档一旦与代码不同步就成负债；"接口/契约变了"是唯一值得多写两遍的场合。
6. ★ **每批开做前先读 §0**（当前优先级），批次之间可穿插但**不并行开新战线**；
   §0.5 降级区的条目只在"被依赖"或"用户点单"时才捡。
