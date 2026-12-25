#pragma once
// x86-64 AT&T 汇编生成器，消费 Sema 已解析的类型、字段偏移与符号。
// 参考 clang/CodeGen/CGExpr.cpp、CGCall.cpp、CGClass.cpp；System V AMD64 ABI。
// 例：标量结果放 rax，局部对象使用栈地址，类按值返回通过隐藏缓冲。
// 栈帧与临时对象空间在函数序言预留。

#include "ast.h"
#include "ast_visitor.h"
#include "type.h"
#include <string>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <climits>

namespace minicc {

// CodeGen 是一个 AST 访问者：分发交给 accept 的虚表分派（见 ast_visitor.h），
// 本类只重写关心的 visit 重载，不再有 if-else + dynamic_pointer_cast 链。
class CodeGen : public AstVisitor {
public:
    // 默认构造即可用：所有状态（输出缓冲、计数器、偏移量表）均有类内默认值
    CodeGen();

    // 生成整个编译单元的汇编代码
    //   unit       —— 整个 AST 的根（函数/类列表经由下面两个参数单独传入）
    //   classTypes —— 全局类类型表（Sema/模板实例化产出，含 ClassLayout）
    //   functions  —— 待发射的函数列表（含模板实例化后的实例）
    //   返回值     —— 完整 .s 文本（.text + .data + .rodata 三段拼装）
    std::string generate(const TranslationUnit& unit,
                         const std::unordered_map<std::string, TypePtr>& classTypes,
                         const std::vector<FuncDeclPtr>& functions);

private:
    // 三个输出缓冲对应 ELF 的三个段，最后在 generate() 里按序拼装：
    // .text 放指令；.data 放可写全局数据（vtable/RTTI）；.rodata 放只读数据（字符串）
    std::ostringstream m_code;      // .text 段（代码）
    std::ostringstream m_data;      // .data 段（全局数据）
    std::ostringstream m_rodata;    // .rodata 段（只读数据）
    // 标签计数器：保证汇编标签全局唯一（else_0、while_begin_1 …）
    int                m_labelCounter = 0;
    // 循环上下文栈（break/continue 的跳转目标）：进入 for/while 压一对
    // {break 出口标签, continue 落点标签}，退出时弹。continue 的落点
    // for 是"增量步"、while 是"条件式"（while 没有独立的增量步）。
    struct LoopLabels { std::string breakLabel; std::string continueLabel; };
    std::vector<LoopLabels> m_loopStack;

    // 当前函数的局部变量偏移量追踪
    // 名字 → 相对 %rbp 的负偏移（如 "x" → -32）；隐式参数 "this" 也登记在此表
    std::unordered_map<std::string, int> m_localVars;
    // 栈分配指针：每新增一个局部变量先 -= 8 再登记（栈向低地址增长）
    int m_currentStackOffset = 0;

    // ── 块作用域析构（RAII 的地基）──────────────────────────────────────
    // 栈上类对象登记：名字 → { 类名, 栈偏移, 尺寸 }
    // [class.dtor] 栈对象在作用域结束时必须自动析构——这张表记住
    // "这个函数里哪些局部是类对象、各自在哪、多大"，块尾据此逆序发射析构
    struct ClassLocalInfo {
        std::string className;
        int offset = 0;     // 相对 %rbp 的负偏移（对象起始地址）
        uint32_t size = 0;  // 对象尺寸（alloc 与清零都用它）
    };
    std::unordered_map<std::string, ClassLocalInfo> m_classLocals;
    // 数组变量追踪（主线 E，[dcl.array]）
    std::unordered_map<std::string, int> m_arrayLocals;  // 局部数组 -> 栈偏移
    std::unordered_set<std::string>     m_arrayGlobals; // 全局数组名字

    // 引用别名的槽存对象地址，按块维护名字以支持遮蔽。
    // 局部有地址的绑定可走别名；形参目前仅可写左值引用保证按地址传递。
    struct RefLocalInfo {
        int     offset = 0;      // 相对 %rbp 的负偏移（槽里放的是地址）
        TypePtr referencedType;  // 被引用对象的类型（决定"读"怎么取）
    };
    std::vector<std::unordered_map<std::string, RefLocalInfo>> m_refScopes;
    // 被调函数的声明（按符号名查）—— 调用点据此判断"这个实参是不是按引用传"。
    // ★ 键是【Sema 已定好的符号名】（mangledName）⇒ 身份只有 Sema 一处裁决，
    //   CodeGen 只是把"已定的身份"翻译成"形参是不是引用"（docs/learn/54 同款思路）。
    std::unordered_map<std::string, FuncDeclPtr>  m_funcBySymbol;

    // 块作用域析构栈：每进一个 BlockStmt 压一层，块内声明的类局部追加进
    // 当前层；块结束时逆序发射本层析构后弹层（LIFO → 逆声明序析构，
    // [class.dtor]/2）。emitBlockStmt 用空列表压栈、返回时恢复外层列表，
    // 天然支持嵌套块——与符号表 enterScope/exitScope 同构。
    std::vector<std::vector<std::string>> m_blockDtorStack;

    // ── 表达式级临时对象区（类模板构造调用 `Box<int>(7)` 的物化点）──
    // 帧布局：序言槽 → 局部声明区 → 【临时区】（ estimateFrameSize 已预留）。
    // m_tempBase = 帧主体字节数（estimateFrameBodyBytes），临时槽从它末尾向低地址接龙；
    // allocTempSlot 与帧估算的 countCtorTempBytes 按【同一遍历序】计数 —— 发射序与
    // 估算序必须一致，否则临时槽写穿帧底（CodegenFrame 单测的红线）。
    int m_tempBase = 0;
    uint32_t m_tempUsed = 0;
    int allocTempSlot(uint32_t size);                 // 分配临时槽，返回 rbp 负偏移
    // 临时对象析构的语境协作：赋值 RHS 的临时对象要先 memcpy 进 lhs 再析构，
    // 故 visit(AssignStmt) 置 m_suppressTempDtor 期间 visit(CallExpr)【不】析构，
    // 由赋值路径拷完后用 m_lastCtorTemp* 记录的信息补发。
    int m_suppressTempDtor = 0;
    int m_lastCtorTempOffset = 0;
    std::string m_lastCtorTempClass;

    // 类按值返回使用 sret 隐藏缓冲，调用方与定义方共用返回类型判据。
    // 例：S x=f(); 可直接用 x 的槽作缓冲；显式实参寄存器随隐藏参数右移。
    bool m_fnReturnsClassByValue = false;  // 当前【定义中】的函数按值返回类
    // 当前函数返回引用时，return 语句交出被引用对象的地址（引用在汇编层就是地址）。
    bool m_fnReturnsReference = false;
    int  m_sretPtrSlot = -1;               // 隐藏返回缓冲指针的栈槽（rbp 负偏移）
    uint32_t m_sretValueSize = 0;          // 返回类型（类）的大小
    // ★ 哨兵不能用 -1：rbp 偏移【全是负数】⇒ -1 是一个合法槽位！
    //   （踩坑现场：`m_sretTargetSlot >= 0` 恒假 ⇒ 拷贝省略的缓冲总被当"未指定"
    //     ⇒ 临时区另分配一块 ⇒ 返回值写进了临时区，变量槽仍是零 ⇒ 静默算错。）
    static constexpr int kNoSretTarget = INT_MIN;   // "下一次 sret 调用没有指定槽"
    int  m_sretTargetSlot = kNoSretTarget; // 下一次 sret 调用的缓冲槽（kNoSretTarget = 自分配临时）
    // 返回缓冲的字节数（按类布局 totalSize 对齐 8）；类不在表里 ⇒ 0（不按值返回）。
    uint32_t sretBufferBytes(const TypePtr& returnType);
    // 帧估算用：数出函数体里所有【按值返回类的调用】需要的返回缓冲字节数。
    // ★ 与构造临时对象的计数【分开走】：本计数只对"按值返回类"的调用生效，
    //   现存程序一个都没有 ⇒ 帧大小逐字节不变（零漂移）。
    uint32_t countSretBytes(std::shared_ptr<BlockStmt> block);
    uint32_t countSretBytesInExpr(const ExprPtr& expr, bool skipOwnBuffer = false);
    // 类值的【取址】：类对象在表达式里没有"标量值"表示，按内存块传递，一律按地址。
    // VarExpr 局部 → 栈槽；全局 → 标签；裸字段 → this+偏移；Member → 递归 + 字段偏移。
    // 与 visit(MemberExpr) 的"子对象取址"约定同源（那边只管类字段这一步）。
    void emitClassAddress(const ExprPtr& expr);

    // 引用槽统一存地址，读写通过该地址进行；初始化与参数两侧共用绑定判据。
    void emitRefValue(const std::string& name, const RefLocalInfo& info);
    // findRefLocal：按名字查"当前作用域里可见的引用绑定"（作用域链由内向外扫）。
    // 查不到返回 nullptr ⇒ 该名字不是引用 ⇒ 走普通局部/全局路径。
    const RefLocalInfo* findRefLocal(const std::string& name) const;
    // 引用返回值的按值读取：rax 当前是被引用对象地址（或标量值），若表达式类型
    // 为标量引用则按所指宽度间接加载到 rax；类/数组引用保持地址（类值约定）。
    // 锚点：clang CGExpr.cpp:EmitLoadOfLValue（[conv.lval] 对引用结果的取载）。
    // 动机：引用在汇编层是地址，但表达式类型在项目中保留引用形态；
    //       值语境（return *it; / v[1]）必须加载，目标语境（v[1] = x）不加载。
    // demo：It& operator*() 返回 int& ⇒ `return *i;` 需 movl (%rax), %eax。
    void emitReferenceResultLoad(const TypePtr& type);
    // 值语境求表达式：先 emitExpr，再对【引用类型的标量结果】做 [conv.lval] 加载。
    // 动机：函数/运算符返回 T& 时汇编层 rax 是地址，但作为值消费（赋值右值、
    //       算术操作数、实参、return 值）必须先取出被引用对象的值。
    // 锚点：clang CodeGenFunction::EmitScalarExpr / EmitLoadOfLValue。
    // demo：T& echo(T& x); int r = echo(a); ⇒ call 后 movl (%rax), %eax。
    void emitValueExpr(const ExprPtr& expr);
    // emitAddressOf：取一个左值的地址（rax = &obj）。
    //   局部标量 → leaq 槽；局部类对象 → leaq 槽；全局 → leaq 标签；
    //   引用变量/形参 → 读它持有的地址；成员 → 对象地址 + 字段偏移；
    //   解引用 *p → 指针值本身就是地址；其余形态 → 退化为值（由调用点先物化临时）。
    void emitAddressOf(const ExprPtr& expr);
    // emitArgument：发一个实参。passByRef 为真 ⇒ 传【地址】（引用绑定）；
    //   为假 ⇒ 传【值】。不可取地址的实参绑定到引用形参时物化一份临时
    //   （[dcl.init.ref]/5.4.2：const 引用可以绑右值）。
    void emitArgument(const ExprPtr& arg, bool passByRef);
    // 查被调函数的声明（按已定符号名）—— 找不到返回 nullptr（调用点按"全按值传"处理）。
    FuncDeclPtr lookupCallee(const std::string& symbol) const;
    // 第 argIndex 个形参是不是【可写的左值引用】（非 const 的 T&）—— 只有它按地址传。
    bool paramNeedsAddress(const FuncDeclPtr& fn, size_t argIndex) const;
    // 帧估算用：数出函数体里所有会被物化的构造调用（与发射端同序遍历）。
    uint32_t countCtorTempBytes(std::shared_ptr<BlockStmt> block);
    uint32_t countCtorTempBytesInExpr(const ExprPtr& expr);

    // 发射"调用 C 的析构函数"：rdi = leaq off(%rbp)（对象地址），按 vtable 有无定虚实。
    // 与 emitDelete 共享；块尾析构是它的"无 free"版（栈对象不经过 malloc）。
    void emitClassDtorCall(const std::string& className, int rbpOffset);

    // return 点就近析构：把【所有活跃作用域层】登记的对象从内到外、层内逆序各发一遍
    // 析构，并顺带保护 rax 里的返回值（析构是 callq，会踩 rax）。
    // 返回值 = 是否真的发了析构；false 时【一个字节都不发】，
    // 从而保证非 RAII 函数的汇编逐字节不变。见 docs/已知边界。
    bool emitDtorsOnReturn();

    // 帧空间预估：扫描函数体内所有局部变量声明并累加占用字节（类类型按布局
    // totalSize 对齐到 8，其余按 8 字节槽）—— 序言的 subq $N 用它，保证类对象
    // （可能 >8B）不越出预留空间。
    // 对照真实编译器：即 LLVM 的 PrologEpilogInserter 帧布局计算，此处为最朴素的
    // "先数后减"一遍扫描。
    uint32_t estimateFrameSize(FuncDeclPtr func);
    uint32_t estimateBlockSize(std::shared_ptr<BlockStmt> block);
    // 帧主体（局部声明 + 序言槽）字节数 —— 临时对象区从它末尾开始接龙，
    // estimateFrameSize = 帧主体 + 临时区。拆出来是为了让发射端拿到临时区起点。
    uint32_t estimateFrameBodyBytes(FuncDeclPtr func);

    // 多继承 upcast：从 derivedClassName 转为 baseClassName 时的偏移量。
    // 返回 0 表示主基类或无继承关系（无需调整）。
    uint32_t getBaseOffset(const std::string& derivedClassName,
                           const std::string& baseClassName) const;

    // 当前类上下文
    // （正在发射成员函数时非空）：支撑裸字段名访问
    // （方法体内写 age 等价于 this->age）与 this 解析
    std::string m_currentClassName;
    TypePtr     m_currentClassType;
    // 全局类类型表指针（generate 传入）：虚调用查 vtable、new 查对象大小时用
    const std::unordered_map<std::string, TypePtr>* m_classTypes = nullptr;

    // 是否出现动态转型：出现则 generate() 末尾补发运行时助手 __minicc_dynamic_cast
    bool m_needsDynamicCastHelper = false;

    // ── 顶层生成 ──
    // 发射一个完整函数：序言 → 形参 spill → 函数体 → 尾声
    void emitFunction(FuncDeclPtr func);

    // ── 隐式特殊成员（[class.copy.ctor]/[class.copy.assign]）──
    // 类名 → 合成的拷贝构造 / 移动构造符号（generate 从函数列表里收）。
    // 逐成员复制时要调【类成员】的拷贝构造，而成员符号由 Sema 的 mangling 定，
    // CodeGen 不许自己拼（同名同参数个数的构造函数靠类型链区分，规则有状态）。
    std::unordered_map<std::string, std::string> m_copyCtorSymbol;
    std::unordered_map<std::string, std::string> m_moveCtorSymbol;
    // 发射"默认化的拷贝/移动构造与赋值"的函数体：逐成员 ——
    //   标量成员 ⇒ 按字段宽度逐字节复制；类成员 ⇒ 调它的拷贝构造（[class.copy.ctor]/9）。
    // dstBase/srcBase 是 %rbp 相对偏移（dst = this 槽，src = 形参槽，槽里放的是地址）。
    void emitDefaultedSpecialMember(const FuncDeclPtr& func);
    // 递归本体：把 clsType 的成员从 src 复制到 dst（按字段偏移，不碰 _vptr）。
    void emitMemberwiseCopyBody(TypePtr clsType, int dstBase, int srcBase, int depth);
    // 复制一段连续字节：dst/src 是 %rbp 相对基址。等价 memcpy（自研链接器无 memcpy
    // 可绑 ⇒ rep movsb 展开，与 visit(VarDeclStmt) 的平凡拷贝同款）。
    void emitByteCopy(int dstBase, int srcBase, uint32_t fieldOffset, uint32_t size,
                      const std::string& what);
    // 为含虚函数的类发射 vtable（.data 段，符号名 _ZTV 前缀）
    void emitVTable(const std::string& className, TypePtr classType);
    // 为含虚函数的类发射 RTTI type_info（.data 段，符号名 _ZTI 前缀）
    // baseClassName 非空时第三槽写入基类 typeinfo 地址（__si_class_type_info 风格）
    void emitRTTI(const std::string& className, TypePtr classType,
                  const std::string& baseClassName);
    // 多继承 thunk 跳板：次表覆写项的 this 归顶跳板
    void emitThunk(const std::string& thunkLabel, const std::string& funcLabel,
                   int thunkAdjust);
    // 把生成期间收集的字符串字面量统一发射到 .rodata（常量池思想）
    void emitStringLiterals();

    // ── 语句生成 ──
    // 语句分发器：accept 走虚表分派到下方对应的 visit 重载（"lowering 降级"的入口）。
    // 分派手法的判据见 include/ast_visitor.h 与 src/sema/semantic_analyzer.h。
    void emitStmt(const StmtPtr& stmt);
    // 复合语句：顺序发射子语句
    void visit(BlockStmt& block) override;
    // 局部变量声明：分配 8B 栈槽 + 发射初始化式（无初始化式则零初始化）
    void visit(VarDeclStmt& decl) override;
    // 赋值：普通变量 / obj.field（字段名在此降级为数字偏移量）
    void visit(AssignStmt& stmt) override;
    // return：结果算进 rax 后直接 leave/ret 撤销栈帧
    void visit(ReturnStmt& stmt) override;
    // delete 语句
    void visit(DeleteStmt& stmt) override;
    // if/else：testq + je 条件跳转的结构化降级
    void visit(IfStmt& stmt) override;
    // while：条件跳出 + 回边 jmp 的循环降级
    void visit(WhileStmt& stmt) override;
    // for：init + cond + body + incr + 回边 的五标签降级
    void visit(ForStmt& stmt) override;
    void visit(SwitchStmt& stmt) override;
    void visit(CaseStmt& stmt) override;
    void visit(DefaultStmt& stmt) override;
    void visit(DoWhileStmt& stmt) override;
    // break/continue：跳循环上下文栈顶记录的出口/增量标签
    void visit(BreakStmt& stmt) override;
    void visit(ContinueStmt& stmt) override;
    // 表达式语句：只求值（价值在副作用），结果 rax 丢弃
    void visit(ExprStmt& stmt) override;

    // ── 表达式生成 ──
    // 每个 visit 把表达式的值算进 rax（单累加器约定）。
    // emitExpr 是表达式分发器（与 emitStmt 同构，走 accept 虚表分派）。
    void emitExpr(const ExprPtr& expr);
    // 整数字面量 → movq $v, %rax
    void visit(IntLiteralExpr& expr) override;
    void visit(CharLiteralExpr& expr) override;
    // 布尔字面量 → movq $0/1, %rax
    void visit(BoolLiteralExpr& expr) override;
    // 字符串字面量 → leaq str_N(%rip), %rax（RIP 相对寻址）
    void visit(StringLiteralExpr& expr) override;
    // 局部变量/类字段加载（两级查找）
    void visit(VarExpr& expr) override;
    // 左值压栈 → 右值 → 运算
    void visit(BinaryExpr& expr) override;
    // 三元表达式 ?:：条件跳转选值（短路——落选支不求值）
    void visit(ConditionalExpr& expr) override;
    void visit(CommaExpr& expr) override;
    // negq / 逻辑非
    void visit(UnaryExpr& expr) override;
    // 普通/方法/虚调用三路分发
    void visit(CallExpr& expr) override;
    // obj.field → [addr+偏移]（字段名降级为偏移量）
    void visit(MemberExpr& expr) override;
    // v[i]（读值）→ 降级为 v.at(i) 成员调用
    // （[expr.sub] 糖化：约定方法 at()，见 ast.h IndexExpr 注释）
    void visit(IndexExpr& expr) override;
    // malloc + 安装 _vptr
    void visit(NewExpr& expr) override;
    // 从栈槽加载 this
    void visit(ThisExpr&) override;
    // nullptr 字面量：无独立 helper，就地发射 xorq
    void visit(NullptrLiteralExpr&) override;
    // dynamic_cast<T*>(e)：操作数进 %rax → 装参 → 调运行时助手，结果回 %rax
    void visit(DynamicCastExpr& expr) override;
    // 发射 RTTI 运行时助手 __minicc_dynamic_cast（沿 typeinfo 基类链匹配）
    void emitDynamicCastHelper();

    // 虚调用经对象 vptr 取槽，间接调用 Sema 已确定签名的方法。
    // 例：Animal* p 指向 Dog 时，p->speak() 使用实际对象的覆写槽。
    void emitVirtualCall(const std::string& className,
                         const std::string& methodName,
                         const std::vector<ExprPtr>& args,
                         uint32_t vtableOffset,
                         int sretBuf = kNoSretTarget,
                         FuncDeclPtr callee = nullptr);

    // ── 辅助 ──
    // 生成全局唯一标签：前缀 + "_" + 计数器，如 else_0、while_begin_1
    std::string newLabel(const std::string& prefix = "L");
    // 写一条指令进 .text（自动带 4 空格缩进，GAS 排版惯例）
    void emit(const std::string& line);
    // 写一行进 .data（vtable/RTTI）
    void emitData(const std::string& line);
    // 写一行进 .rodata（字符串常量）
    void emitRodata(const std::string& line);
    // 写一条 GAS 行注释 "# ..."：把编译期决策写进 .s，教学可观测性手段
    void emitComment(const std::string& comment);

    // 字符串字面量收集
    // （生成期间登记，结束时由 emitStringLiterals 统一发射到 .rodata）
    std::vector<std::pair<std::string, std::string>> m_stringLiterals; // label → value
    // 登记一个字符串字面量并返回引用标签（稍后 leaq 取址）；本实现不做去重
    std::string addStringLiteral(const std::string& value);
};

} // namespace minicc
