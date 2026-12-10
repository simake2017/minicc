// 常量折叠实现，支持算术、条件、逗号与已知常量变量。
// 参考 clang/AST/ExprConstant.cpp。
// 例：(2 + 3) + x → 5 + x；(1, 7) → 7。

#include "constant_folder.h"

#include <iostream>
#include <format>

namespace minicc {

// ── 日志用的表达式简写 ─────────────────────────────────────────────────────────
std::string ConstantFolder::describe(const ExprPtr& expr) {
    if (!expr) return "?";
    switch (expr->kind) {
        case NodeKind::IntLiteral:
            return std::format("{}", static_cast<IntLiteralExpr&>(*expr).value);
        case NodeKind::BoolLiteral:
            return static_cast<BoolLiteralExpr&>(*expr).value ? "true" : "false";
        case NodeKind::CharLiteral: {
            auto& c = static_cast<CharLiteralExpr&>(*expr);
            char ch = static_cast<char>(c.value);
            if (ch >= 32 && ch < 127 && ch != '\'' && ch != '\\')
                return std::format("'{}'", ch);
            return std::format("'\\x{:02x}'", c.value & 0xff);
        }
        case NodeKind::Binary: {
            auto& b = static_cast<BinaryExpr&>(*expr);
            const char* opStr = "?";
            switch (b.op) {
                case BinaryOp::Add: opStr = "+";  break;
                case BinaryOp::Sub: opStr = "-";  break;
                case BinaryOp::Mul: opStr = "*";  break;
                case BinaryOp::Div: opStr = "/";  break;
                case BinaryOp::Mod: opStr = "%";  break;
                case BinaryOp::Eq:  opStr = "=="; break;
                case BinaryOp::Neq: opStr = "!="; break;
                case BinaryOp::Lt:  opStr = "<";  break;
                case BinaryOp::Gt:  opStr = ">";  break;
                case BinaryOp::Le:  opStr = "<="; break;
                case BinaryOp::Ge:  opStr = ">="; break;
                case BinaryOp::And: opStr = "&&"; break;
                case BinaryOp::Or:  opStr = "||"; break;
            }
            return std::format("({} {} {})", describe(b.left), opStr, describe(b.right));
        }
        case NodeKind::Unary: {
            auto& u = static_cast<UnaryExpr&>(*expr);
            return std::format("({}{})", u.op == UnaryOp::Neg ? "-" : "!",
                               describe(u.operand));
        }
        case NodeKind::Conditional: {
            auto& c = static_cast<ConditionalExpr&>(*expr);
            return std::format("({} ? {} : {})", describe(c.condition),
                               describe(c.thenExpr), describe(c.elseExpr));
        }
        case NodeKind::Comma: {
            auto& c = static_cast<CommaExpr&>(*expr);
            return std::format("({}, {})", describe(c.left), describe(c.right));
        }
        case NodeKind::Call: {
            auto& c = static_cast<CallExpr&>(*expr);
            std::string name = "?";
            if (c.callee && c.callee->kind == NodeKind::Var)
                name = static_cast<VarExpr&>(*c.callee).name;
            std::string args;
            for (size_t i = 0; i < c.arguments.size(); i++) {
                if (i) args += ", ";
                args += describe(c.arguments[i]);
            }
            return std::format("{}({})", name, args);
        }
        default:
            return "<expr>";
    }
}

// ── 纯函数试算 ────────────────────────────────────────────────────────────────
std::optional<int64_t> ConstantFolder::tryBinary(BinaryOp op, int64_t l, int64_t r) {
    switch (op) {
        case BinaryOp::Add: return l + r;
        case BinaryOp::Sub: return l - r;
        case BinaryOp::Mul: return l * r;
        case BinaryOp::Div: return r == 0 ? std::nullopt : std::optional<int64_t>(l / r);
        case BinaryOp::Mod: return r == 0 ? std::nullopt : std::optional<int64_t>(l % r);
        case BinaryOp::Eq:  return l == r;
        case BinaryOp::Neq: return l != r;
        case BinaryOp::Lt:  return l < r;
        case BinaryOp::Gt:  return l > r;
        case BinaryOp::Le:  return l <= r;
        case BinaryOp::Ge:  return l >= r;
        case BinaryOp::And: return (l != 0 && r != 0);
        case BinaryOp::Or:  return (l != 0 || r != 0);
    }
    return std::nullopt;
}

// 字面量 → (值, 形态)；非字面量返回 nullopt。
// 三种字面量都算常量：`true + 1` 与 `'A' + 1` 在 [expr.const] 下与 `4 + 1` 同性质。
// 形态：IntLiteral 用后缀决定的 literalType（未标注按 int，[lex.icon]），
// Bool/Char 是各自类型 —— 参与算术前由 usualArithType 统一提升。
// 只认 IntLiteral 会让 `K<true + 1>` 在求值器这一层落空（TODO.md O 组第 2 条）；
// 只返回值不返形态会让 `K<4L + 1>` 与 `K<5>` 合并成同一实例（O 组第 3 条）。
static std::optional<ConstantFolder::IntegralValue> literalValue(const ExprPtr& e) {
    using IV = ConstantFolder::IntegralValue;
    if (!e) return std::nullopt;
    switch (e->kind) {
        case NodeKind::IntLiteral: {
            auto& lit = static_cast<IntLiteralExpr&>(*e);
            return IV{lit.value, lit.literalType ? lit.literalType : Type::makeInt()};
        }
        case NodeKind::BoolLiteral:
            return IV{static_cast<BoolLiteralExpr&>(*e).value ? 1 : 0, Type::makeBool()};
        case NodeKind::CharLiteral:
            return IV{static_cast<CharLiteralExpr&>(*e).value, Type::makeChar()};
        default:
            return std::nullopt;
    }
}

// [expr.arith.conv]/1 的整型分支（简化版）：bool/char/short 先按 [conv.prom]/2,6
// 提升为 int，再取较宽者。本项目只需区分「long 家族」与「int」两级。
// demo：usualArithType(long, int) ⇒ long（`4L + 1` 的形态是 long，不是 int）
//       usualArithType(char, int) ⇒ int （`'A' + 1` 提升后就是 int）
static TypePtr usualArithType(const TypePtr& l, const TypePtr& r) {
    const auto isWide = [](const TypePtr& t) {
        if (!t) return false;
        switch (t->kind) {
            case TypeKind::Long:     case TypeKind::ULong:
            case TypeKind::LongLong: case TypeKind::ULongLong:
                return true;
            default:
                return false;
        }
    };
    if (isWide(l) || isWide(r)) return Type::makeLong();
    return Type::makeInt();
}

// ── 递归折叠 ──────────────────────────────────────────────────────────────────
ExprPtr ConstantFolder::foldNode(ExprPtr expr) {
    if (!expr) return nullptr;

    switch (expr->kind) {
        // ── 二元表达式：子树先折，双字面量则试算 ──
        // demo：(2 + 3) + x ⇒ 5 + x（左子树折掉，本节点保留，换过孩子）
        case NodeKind::Binary: {
            auto& b = static_cast<BinaryExpr&>(*expr);
            ExprPtr l = foldNode(b.left);
            ExprPtr r = foldNode(b.right);
            // 先回写替换后的子节点，使日志描述与实际折叠的树一致。
            b.left = std::move(l);
            b.right = std::move(r);

            auto lhs = literalValue(b.left);
            auto rhs = literalValue(b.right);
            if (lhs && rhs) {
                if (auto v = tryBinary(b.op, lhs->value, rhs->value)) {
                    // 比较/逻辑运算的产物是 bool 字面量，算术的是整型字面量；
                    // 算术结果的形态按 usual arithmetic conversions 取，不能一律 int。
                    const bool isBool = (b.op >= BinaryOp::Eq && b.op <= BinaryOp::Or);
                    std::cout << std::format("  [fold] {} → {}\n",
                                             describe(expr), *v);
                    if (isBool) return std::make_shared<BoolLiteralExpr>(*v != 0);
                    return std::make_shared<IntLiteralExpr>(
                        *v, usualArithType(lhs->type, rhs->type));
                }
                // 除零：不折（保留运行期语义，除零不在此求值）
            }
            return expr;
        }

        // ── 一元表达式：-字面量 / !字面量 ──
        // ★ 只折 Neg/Not：Addr（&x）/ Deref（*p）的操作数必须是真 lvalue，
        //   折成字面量会让 codegen 生成野地址 —— 整棵子树原样保留。
        case NodeKind::Unary: {
            auto& u = static_cast<UnaryExpr&>(*expr);
            if (u.op != UnaryOp::Neg && u.op != UnaryOp::Not) return expr;
            u.operand = foldNode(u.operand);
            auto* li = (u.operand && u.operand->kind == NodeKind::IntLiteral)
                           ? &static_cast<IntLiteralExpr&>(*u.operand) : nullptr;
            if (li) {
                if (u.op == UnaryOp::Neg) {
                    std::cout << std::format("  [fold] {} → {}\n",
                                             describe(expr), -li->value);
                    // 一元负号不改形态（[expr.unary.op]/7）：-4L 仍是 long，
                    // 丢掉 literalType 会让 `K<-4L>` 与 `K<-4>` 撞同一个实例。
                    return std::make_shared<IntLiteralExpr>(-li->value, li->literalType);
                }
                if (u.op == UnaryOp::Not) {
                    std::cout << std::format("  [fold] {} → {}\n",
                                             describe(expr), (li->value == 0) ? "true" : "false");
                    return std::make_shared<BoolLiteralExpr>(li->value == 0);
                }
            }
            return expr;
        }

        // ── 三元表达式：常量条件 ⇒ 死分支消除 ──
        // demo：true ? 11 : 22 ⇒ 11（else 支整体消掉，副作用不会生成）
        case NodeKind::Conditional: {
            auto& c = static_cast<ConditionalExpr&>(*expr);
            c.condition = foldNode(c.condition);
            c.thenExpr  = foldNode(c.thenExpr);
            c.elseExpr  = foldNode(c.elseExpr);

            // 条件折成字面量（bool 或 int 都可当条件，与 codegen testq 一致）
            const ExprPtr& cond = c.condition;
            int64_t cv = 0;
            bool haveConst = false;
            if (cond && cond->kind == NodeKind::BoolLiteral) {
                cv = static_cast<BoolLiteralExpr&>(*cond).value ? 1 : 0;
                haveConst = true;
            } else if (cond && cond->kind == NodeKind::IntLiteral) {
                cv = static_cast<IntLiteralExpr&>(*cond).value;
                haveConst = true;
            }
            if (haveConst) {
                ExprPtr picked = (cv != 0) ? c.thenExpr : c.elseExpr;
                std::cout << std::format("  [fold] {} → {}\n",
                                         describe(expr), describe(picked));
                return picked;
            }
            return expr;
        }

        // 常量传播：const int c = 4; 中的 c * 2 可折成 8。
        // 未知名字保持原样，由 Sema 回调决定哪些变量是编译期常量。
        case NodeKind::Var: {
            if (!m_constResolver) return expr;
            auto& v = static_cast<VarExpr&>(*expr);
            auto cv = m_constResolver(v.name); // mrd 从等级的常量去解析出来
            if (!cv.has_value()) return expr;
            std::cout << std::format(
                "  [fold] {} → {} （常量传播：编译期常量表命中）\n",
                v.name, cv->value);
            return std::make_shared<IntLiteralExpr>(cv->value, cv->type);
        }

        // ── 逗号表达式：左操作数纯字面量（无副作用）⇒ 丢弃，值即右操作数 ──
        // 与恒定三元同款死代码消除；左操作数有副作用（调用/赋值…）则保留。
        case NodeKind::Comma: {
            auto& cm = static_cast<CommaExpr&>(*expr);
            cm.left  = foldNode(cm.left);
            cm.right = foldNode(cm.right);
            const bool leftPure =
                cm.left && (cm.left->kind == NodeKind::IntLiteral
                            || cm.left->kind == NodeKind::BoolLiteral
                            || cm.left->kind == NodeKind::CharLiteral);
            if (leftPure) {
                std::cout << std::format("  [fold] {} → {}\n",
                                         describe(expr), describe(cm.right));
                return cm.right;
            }
            return expr;
        }

        // ── 其他节点：本折迭代不深入（Call/Member 等保持原样）──
        default:
            return expr;
    }
}

ExprPtr ConstantFolder::fold(ExprPtr expr) {
    if (!expr) return nullptr;
    return foldNode(std::move(expr));
}

// ── NTTP 实参求值 ─────────────────────────────────────────────────────────────
std::optional<ConstantFolder::IntegralValue>
ConstantFolder::evaluateIntegral(ExprPtr expr) {
    ExprPtr folded = fold(std::move(expr));
    if (!folded) return std::nullopt;
    if (folded->kind == NodeKind::IntLiteral) {
        auto& lit = static_cast<IntLiteralExpr&>(*folded);
        // 形态：字面量自己带的（4L 是 long）；老构造点没标 ⇒ int（[lex.icon]/2）
        return IntegralValue{lit.value, lit.literalType ? lit.literalType
                                                        : Type::makeInt()};
    }
    if (folded->kind == NodeKind::BoolLiteral)
        return IntegralValue{static_cast<BoolLiteralExpr&>(*folded).value ? 1 : 0,
                             Type::makeBool()};
    if (folded->kind == NodeKind::CharLiteral)
        return IntegralValue{static_cast<CharLiteralExpr&>(*folded).value,
                             Type::makeChar()};
    return std::nullopt;
}

}  // namespace minicc
