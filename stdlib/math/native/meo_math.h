#ifndef MEO_STD_MATH_H
#define MEO_STD_MATH_H
#include <stdint.h>
#include <math.h>

static int64_t meoMathClass(double x) {
    return isnan(x) ? 2 : isinf(x) ? 1 : 0;
}
static double meoMathAbs(double x) { return fabs(x); }
static double meoMathFloor(double x) { return floor(x); }
static double meoMathCeil(double x) { return ceil(x); }
static double meoMathRound(double x) { return round(x); }
static double meoMathTrunc(double x) { return trunc(x); }
static double meoMathSqrt(double x) { return sqrt(x); }
static double meoMathCbrt(double x) { return cbrt(x); }
static double meoMathExp(double x) { return exp(x); }
static double meoMathExp2(double x) { return exp2(x); }
static double meoMathLog(double x) { return log(x); }
static double meoMathLog2(double x) { return log2(x); }
static double meoMathLog10(double x) { return log10(x); }
static double meoMathSin(double x) { return sin(x); }
static double meoMathCos(double x) { return cos(x); }
static double meoMathTan(double x) { return tan(x); }
static double meoMathAsin(double x) { return asin(x); }
static double meoMathAcos(double x) { return acos(x); }
static double meoMathAtan(double x) { return atan(x); }
static double meoMathAtan2(double x, double y) { return atan2(x, y); }
static double meoMathPow(double x, double y) { return pow(x, y); }
static double meoMathHypot(double x, double y) { return hypot(x, y); }
static double meoMathCopySign(double x, double y) { return copysign(x, y); }
#endif
