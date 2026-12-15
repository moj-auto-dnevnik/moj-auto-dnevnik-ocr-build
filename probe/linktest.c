/* Probno povezivanje: najmanji program koji koristi biblioteku. Sluzi samo da alat za povezivanje
 * potvrdi da biblioteka nema nedefinisanih simbola. Ne definise nijednu funkciju biblioteke. */
#include "onnxruntime_c_api.h"

int main(void) {
  const OrtApiBase* base = OrtGetApiBase();
  return base != 0 && base->GetVersionString() != 0 ? 0 : 1;
}
