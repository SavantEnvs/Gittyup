#include <vector>
// Sum a vector of integers.
namespace demo {
class Summer {
public:
  int sum(const std::vector<int> &values) const {
    int total = 0; /* running total */
    for (int v : values) total += v;
    return total;
  }
};
} // namespace demo
const char *kGreeting = "hello world";
