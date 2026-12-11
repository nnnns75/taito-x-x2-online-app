/* x2 : noms des fonctions de musl copiées (voir libm.h) */
#ifndef X2M_NAMES_H
#define X2M_NAMES_H
#include <math.h>
#ifndef hidden
#define hidden
#include "x2m.h"
#endif
#define sin x2m_sin
#define cos x2m_cos
#define tan x2m_tan
#define __sin x2m__sin
#define __cos x2m__cos
#define __tan x2m__tan
#define __rem_pio2 x2m__rem_pio2
#define __rem_pio2_large x2m__rem_pio2_large
#define atan x2m_atan
#define atan2 x2m_atan2
#define asin x2m_asin
#define acos x2m_acos
#define exp x2m_exp
#define log x2m_log
#define log10 x2m_log10
#define pow x2m_pow
#define sinh x2m_sinh
#define cosh x2m_cosh
#define tanh x2m_tanh
#define expm1 x2m_expm1
#define __expo2 x2m__expo2
#define __math_oflow x2m__math_oflow
#define __math_uflow x2m__math_uflow
#define __math_xflow x2m__math_xflow
#define __math_invalid x2m__math_invalid
#define __math_divzero x2m__math_divzero
#define __exp_data x2m__exp_data
#define __log_data x2m__log_data
#define __pow_log_data x2m__pow_log_data
#include "x2m.h"
#endif
