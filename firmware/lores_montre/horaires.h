#pragma once
#include <time.h>
// Identifiant croissant du dernier créneau atteint, en heure locale.
inline int creneauMeteo(const tm &d) {
  const int y=d.tm_year+1899;
  return (y*365+y/4-y/100+y/400+d.tm_yday)*3 + (d.tm_hour>=17 ? 3 : d.tm_hour>=12 ? 2 : d.tm_hour>=7 ? 1 : 0);
}
