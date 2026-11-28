#include "calculator_engine.h"

#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <cmath>
#include <cctype>

namespace {

class MathParser {
public:
    explicit MathParser(const QString& src) : s_(src), pos_(0) {}

    bool parse(double& out) {
        skipWs();
        if (pos_ >= s_.size()) return false;
        out = parseExpr();
        skipWs();
        return ok_ && pos_ == s_.size() && std::isfinite(out);
    }

private:
    void skipWs() {
        while (pos_ < s_.size() && s_.at(pos_).isSpace()) ++pos_;
    }

    QChar peek() const { return pos_ < s_.size() ? s_.at(pos_) : QChar(); }

    bool match(QChar c) {
        skipWs();
        if (peek() == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    double parseExpr() {
        double v = parseTerm();
        while (ok_) {
            if (match('+')) {
                // Support `100 + 18%` -> `100 * 1.18`
                skipWs();
                int saved = pos_;
                bool pct = false;
                double rhs = parseTermPercent(&pct);
                v = pct ? v * (1.0 + rhs / 100.0) : (v + rhs);
                Q_UNUSED(saved);
            } else if (match('-')) {
                skipWs();
                bool pct = false;
                double rhs = parseTermPercent(&pct);
                v = pct ? v * (1.0 - rhs / 100.0) : (v - rhs);
            } else {
                break;
            }
        }
        return v;
    }

    double parseTermPercent(bool* isPercent) {
        *isPercent = false;
        double v = parsePower();
        skipWs();
        if (peek() == '%' && (pos_ + 1 >= s_.size() || !s_.at(pos_ + 1).isDigit())) {
            // Check if '%' acts as percentage suffix rather than modulo operator
            int after = pos_ + 1;
            while (after < s_.size() && s_.at(after).isSpace()) ++after;
            if (after >= s_.size() || s_.at(after) == ')' || s_.at(after) == '+' || s_.at(after) == '-') {
                ++pos_;
                *isPercent = true;
                return v;
            }
        }
        while (ok_) {
            if (match('*')) v *= parsePower();
            else if (match('/')) {
                double d = parsePower();
                if (d == 0.0) { ok_ = false; return 0.0; }
                v /= d;
            } else if (match('%')) {
                double d = parsePower();
                if (d == 0.0) { ok_ = false; return 0.0; }
                v = std::fmod(v, d);
            } else {
                break;
            }
        }
        return v;
    }

    double parseTerm() {
        double v = parsePower();
        while (ok_) {
            if (match('*')) v *= parsePower();
            else if (match('/')) {
                double d = parsePower();
                if (d == 0.0) { ok_ = false; return 0.0; }
                v /= d;
            } else if (match('%')) {
                double d = parsePower();
                if (d == 0.0) { ok_ = false; return 0.0; }
                v = std::fmod(v, d);
            } else {
                break;
            }
        }
        return v;
    }

    double parsePower() {
        double base = parseUnary();
        if (match('^')) {
            double exp = parsePower();
            return std::pow(base, exp);
        }
        return base;
    }

    double parseUnary() {
        if (match('+')) return parseUnary();
        if (match('-')) return -parseUnary();
        return parsePrimary();
    }

    double parsePrimary() {
        skipWs();
        if (match('(')) {
            double v = parseExpr();
            if (!match(')')) { ok_ = false; return 0.0; }
            return v;
        }
        // Hex / binary integer literals
        if (pos_ + 2 < s_.size() && s_.at(pos_) == '0') {
            QChar next = s_.at(pos_ + 1).toLower();
            if (next == 'x') {
                int start = pos_ + 2;
                int end = start;
                while (end < s_.size() && std::isxdigit(s_.at(end).unicode())) ++end;
                if (end > start) {
                    bool ok = false;
                    qulonglong val = s_.mid(start, end - start).toULongLong(&ok, 16);
                    if (ok) { pos_ = end; return static_cast<double>(val); }
                }
            } else if (next == 'b') {
                int start = pos_ + 2;
                int end = start;
                while (end < s_.size() && (s_.at(end) == '0' || s_.at(end) == '1')) ++end;
                if (end > start) {
                    bool ok = false;
                    qulonglong val = s_.mid(start, end - start).toULongLong(&ok, 2);
                    if (ok) { pos_ = end; return static_cast<double>(val); }
                }
            }
        }
        // Identifiers (functions & constants)
        if (pos_ < s_.size() && s_.at(pos_).isLetter()) {
            int start = pos_;
            while (pos_ < s_.size() && (s_.at(pos_).isLetterOrNumber() || s_.at(pos_) == '_')) ++pos_;
            const QString id = s_.mid(start, pos_ - start).toLower();
            if (id == QStringLiteral("pi")) return M_PI;
            if (id == QStringLiteral("e")) return M_E;
            if (match('(')) {
                double arg = parseExpr();
                if (!match(')')) { ok_ = false; return 0.0; }
                if (id == QStringLiteral("sqrt")) { if (arg < 0) ok_ = false; return std::sqrt(arg); }
                if (id == QStringLiteral("abs")) return std::abs(arg);
                if (id == QStringLiteral("round")) return std::round(arg);
                if (id == QStringLiteral("floor")) return std::floor(arg);
                if (id == QStringLiteral("ceil")) return std::ceil(arg);
                if (id == QStringLiteral("sin")) return std::sin(arg);
                if (id == QStringLiteral("cos")) return std::cos(arg);
                if (id == QStringLiteral("tan")) return std::tan(arg);
                if (id == QStringLiteral("log") || id == QStringLiteral("log10")) return std::log10(arg);
                if (id == QStringLiteral("ln")) return std::log(arg);
            }
            ok_ = false;
            return 0.0;
        }
        // Numbers (supporting commas inside digits)
        int start = pos_;
        bool seenDigit = false;
        while (pos_ < s_.size()) {
            QChar ch = s_.at(pos_);
            if (ch.isDigit()) { seenDigit = true; ++pos_; }
            else if (ch == '.' || ch == ',') { ++pos_; }
            else break;
        }
        if (!seenDigit) { ok_ = false; return 0.0; }
        QString numStr = s_.mid(start, pos_ - start).remove(',');
        bool numOk = false;
        double val = numStr.toDouble(&numOk);
        if (!numOk) { ok_ = false; return 0.0; }
        return val;
    }

    QString s_;
    int pos_;
    bool ok_ = true;
};

QString formatNumber(double v) {
    if (std::abs(v) < 1e-12) v = 0.0;
    if (std::abs(v - std::round(v)) < 1e-9 && std::abs(v) < 1e14) {
        return QString::number(static_cast<qlonglong>(std::llround(v)));
    }
    QString s = QString::number(v, 'f', 6);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) {
        const bool wasDot = s.endsWith('.');
        s.chop(1);
        if (wasDot) break;
    }
    return s;
}

}  // namespace

CalcResult CalculatorEngine::evaluate(const QString& rawInput) {
    const QString input = rawInput.trimmed();
    if (input.isEmpty()) return {};
    const QString lower = input.toLower();

    // Time & Unix timestamp shortcuts
    if (lower == QStringLiteral("now") || lower == QStringLiteral("time")) {
        const QDateTime dt = QDateTime::currentDateTime();
        return {true, QStringLiteral("Current Local Time"), dt.toString(QStringLiteral("ddd dd MMM yyyy, hh:mm:ss AP")), QStringLiteral("Time")};
    }
    if (lower == QStringLiteral("utc")) {
        const QDateTime dt = QDateTime::currentDateTimeUtc();
        return {true, QStringLiteral("Current UTC Time"), dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss 'UTC'")), QStringLiteral("Time")};
    }
    if (lower == QStringLiteral("epoch") || lower == QStringLiteral("unix")) {
        return {true, QStringLiteral("Unix Timestamp (seconds)"), QString::number(QDateTime::currentSecsSinceEpoch()), QStringLiteral("Time")};
    }
    static const QRegularExpression kUnixRe(QStringLiteral("^(?:unix|epoch|ts)\\s+(\\d{9,13})$"));
    if (auto m = kUnixRe.match(lower); m.hasMatch()) {
        qint64 rawTs = m.captured(1).toLongLong();
        const bool isMs = m.captured(1).length() > 11;
        const QDateTime dt = isMs ? QDateTime::fromMSecsSinceEpoch(rawTs) : QDateTime::fromSecsSinceEpoch(rawTs);
        return {true, QStringLiteral("Timestamp %1").arg(m.captured(1)), dt.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss AP")), QStringLiteral("Time")};
    }

    // Percentage: `18% of 4500`
    static const QRegularExpression kPctOfRe(QStringLiteral("^([\\d.,]+)\\s*%\\s*of\\s+(.+)$"));
    if (auto m = kPctOfRe.match(lower); m.hasMatch()) {
        bool ok = false;
        double pct = m.captured(1).remove(',').toDouble(&ok);
        double rhs = 0.0;
        if (ok && MathParser(m.captured(2)).parse(rhs)) {
            double res = (pct / 100.0) * rhs;
            return {true, QStringLiteral("%1% of %2").arg(formatNumber(pct), formatNumber(rhs)), formatNumber(res), QStringLiteral("Percentage")};
        }
    }

    // Base conversion: `255 to hex`, `0xff to dec`, `42 to bin`
    static const QRegularExpression kBaseRe(QStringLiteral("^(.+?)\\s+(?:to|in)\\s+(hex|bin|oct|dec)$"));
    if (auto m = kBaseRe.match(lower); m.hasMatch()) {
        double v = 0.0;
        if (MathParser(m.captured(1)).parse(v)) {
            const qlonglong iv = static_cast<qlonglong>(std::llround(v));
            const QString target = m.captured(2);
            QString formatted;
            if (target == QStringLiteral("hex")) formatted = QStringLiteral("0x") + QString::number(iv, 16).toUpper();
            else if (target == QStringLiteral("bin")) formatted = QStringLiteral("0b") + QString::number(iv, 2);
            else if (target == QStringLiteral("oct")) formatted = QStringLiteral("0o") + QString::number(iv, 8);
            else formatted = QString::number(iv);
            return {true, QStringLiteral("%1 → %2").arg(m.captured(1).trimmed(), target.toUpper()), formatted, QStringLiteral("Base")};
        }
    }

    // Direct hex / binary inspection (`0xff`, `0b1010`)
    static const QRegularExpression kDirectBaseRe(QStringLiteral("^(0x[0-9a-f]+|0b[01]+)$"));
    if (auto m = kDirectBaseRe.match(lower); m.hasMatch()) {
        double v = 0.0;
        if (MathParser(lower).parse(v)) {
            const qlonglong iv = static_cast<qlonglong>(std::llround(v));
            return {true, QStringLiteral("%1 (decimal)").arg(m.captured(1)), QString::number(iv), QStringLiteral("Base")};
        }
    }

    // Unit conversions
    static const QRegularExpression kUnitRe(QStringLiteral("^(-?[\\d.,]+)\\s*([a-z°]+)\\s+(?:to|in)\\s+([a-z°]+)$"));
    if (auto m = kUnitRe.match(lower); m.hasMatch()) {
        bool ok = false;
        double val = m.captured(1).remove(',').toDouble(&ok);
        const QString from = m.captured(2);
        const QString to = m.captured(3);
        if (ok) {
            auto unitResult = [&](double out, const QString& unit) -> CalcResult {
                return {true, QStringLiteral("%1 %2 → %3").arg(formatNumber(val), from, to), formatNumber(out) + QLatin1Char(' ') + unit, QStringLiteral("Unit")};
            };
            if (from == QStringLiteral("px") && to == QStringLiteral("rem")) return unitResult(val / 16.0, QStringLiteral("rem"));
            if (from == QStringLiteral("rem") && to == QStringLiteral("px")) return unitResult(val * 16.0, QStringLiteral("px"));
            if (from == QStringLiteral("km") && (to == QStringLiteral("mi") || to == QStringLiteral("miles"))) return unitResult(val * 0.621371, QStringLiteral("mi"));
            if ((from == QStringLiteral("mi") || from == QStringLiteral("miles")) && to == QStringLiteral("km")) return unitResult(val / 0.621371, QStringLiteral("km"));
            if (from == QStringLiteral("kg") && (to == QStringLiteral("lb") || to == QStringLiteral("lbs"))) return unitResult(val * 2.2046226, QStringLiteral("lb"));
            if ((from == QStringLiteral("lb") || from == QStringLiteral("lbs")) && to == QStringLiteral("kg")) return unitResult(val / 2.2046226, QStringLiteral("kg"));
            if ((from == QStringLiteral("c") || from == QStringLiteral("°c")) && (to == QStringLiteral("f") || to == QStringLiteral("°f"))) return unitResult(val * 9.0 / 5.0 + 32.0, QStringLiteral("°F"));
            if ((from == QStringLiteral("f") || from == QStringLiteral("°f")) && (to == QStringLiteral("c") || to == QStringLiteral("°c"))) return unitResult((val - 32.0) * 5.0 / 9.0, QStringLiteral("°C"));
            if (from == QStringLiteral("gb") && to == QStringLiteral("mb")) return unitResult(val * 1024.0, QStringLiteral("MB"));
            if (from == QStringLiteral("mb") && to == QStringLiteral("gb")) return unitResult(val / 1024.0, QStringLiteral("GB"));
            if (from == QStringLiteral("tb") && to == QStringLiteral("gb")) return unitResult(val * 1024.0, QStringLiteral("GB"));
            if (from == QStringLiteral("gb") && to == QStringLiteral("tb")) return unitResult(val / 1024.0, QStringLiteral("TB"));
        }
    }

    // Require at least one math operator/paren/function so bare digits like "2026" don't hijack app search
    static const QRegularExpression kHasMathOpRe(QStringLiteral("[+\\-*/^%()]|^(?:sqrt|abs|round|floor|ceil|sin|cos|tan|log|ln)\\("));
    if (!kHasMathOpRe.match(lower).hasMatch()) {
        return {};
    }

    double result = 0.0;
    if (!MathParser(input).parse(result)) {
        return {};
    }
    return {true, input, formatNumber(result), QStringLiteral("Calculator")};
}
