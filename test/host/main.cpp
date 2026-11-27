#include "test.h"
int g_fail = 0, g_pass = 0;
void test_text();
void test_adv();
void test_fanlamp();
int main() {
  test_text();
  test_adv();
  test_fanlamp();
  printf("%d controlli superati, %d falliti\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
