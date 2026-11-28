#pragma once

#include <QString>

struct CalcResult {
    bool valid = false;
    QString expression;
    QString result;
    QString category;  // e.g. "Math", "Percentage", "Base", "Unit", "Time"
};

/**
 * Evaluates arithmetic expressions, percentage queries (`18% of 4500`, `100 + 15%`),
 * base conversions (`0xff`, `255 to hex`, `42 to bin`), common unit conversions,
 * and unix epoch / current time conversions cleanly without external processes.
 */
class CalculatorEngine {
public:
    static CalcResult evaluate(const QString& rawInput);
};
