/* x2 : à inclure APRÈS <math.h> dans le code dont les calculs comptent pour le jeu (fonctions du
   jeu : msvcrt, d3dx9…). Remplace les fonctions de la libm du système, qui diffèrent au dernier bit
   entre Linux et Windows (désynchronisation en ligne, Chaos Code), par la copie de musl (xmath/). */
#ifndef X2M_DET_H
#define X2M_DET_H
#include "x2m.h"
static inline float x2m_sinf(float x) { return (float)x2m_sin(x); }
static inline float x2m_cosf(float x) { return (float)x2m_cos(x); }
static inline float x2m_tanf(float x) { return (float)x2m_tan(x); }
static inline float x2m_acosf(float x) { return (float)x2m_acos(x); }
static inline float x2m_asinf(float x) { return (float)x2m_asin(x); }
static inline float x2m_atanf(float x) { return (float)x2m_atan(x); }
static inline float x2m_atan2f(float y, float x) { return (float)x2m_atan2(y, x); }
static inline float x2m_powf(float x, float y) { return (float)x2m_pow(x, y); }
#define sin(...) x2m_sin(__VA_ARGS__)
#define cos(...) x2m_cos(__VA_ARGS__)
#define tan(...) x2m_tan(__VA_ARGS__)
#define asin(...) x2m_asin(__VA_ARGS__)
#define acos(...) x2m_acos(__VA_ARGS__)
#define atan(...) x2m_atan(__VA_ARGS__)
#define atan2(...) x2m_atan2(__VA_ARGS__)
#define exp(...) x2m_exp(__VA_ARGS__)
#define log(...) x2m_log(__VA_ARGS__)
#define log10(...) x2m_log10(__VA_ARGS__)
#define pow(...) x2m_pow(__VA_ARGS__)
#define sinh(...) x2m_sinh(__VA_ARGS__)
#define cosh(...) x2m_cosh(__VA_ARGS__)
#define tanh(...) x2m_tanh(__VA_ARGS__)
#define sinf(...) x2m_sinf(__VA_ARGS__)
#define cosf(...) x2m_cosf(__VA_ARGS__)
#define tanf(...) x2m_tanf(__VA_ARGS__)
#define asinf(...) x2m_asinf(__VA_ARGS__)
#define acosf(...) x2m_acosf(__VA_ARGS__)
#define atanf(...) x2m_atanf(__VA_ARGS__)
#define atan2f(...) x2m_atan2f(__VA_ARGS__)
#define powf(...) x2m_powf(__VA_ARGS__)
#endif
