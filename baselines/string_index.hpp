#pragma once
#if defined(BASE_RIBBON)
#include "baselines/ribbon/string.hpp"
#elif defined(BASE_BURR)
#include "baselines/burr/string.hpp"
#elif defined(BASE_VLBURR)
#include "baselines/vl-burr/string.hpp"
#elif defined(BASE_OTHELLO)
#include "baselines/othello/string.hpp"
#elif defined(BASE_AUTOCSF)
#include "baselines/autocsf/string.hpp"
#else
#error Select one baseline
#endif
