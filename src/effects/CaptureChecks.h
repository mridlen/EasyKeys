#pragma once

// Goes in front of every file of NeuralAmpModelerCore, and of what uses it (see CMakeLists.txt). Its files come from anywhere,
// and it takes what they say about themselves for true: numbers are read without looking whether there are any more, and
// sizes that don't fit each other end up beside the memory they are for. Here both are found out, and thrown.

#include <cstddef>
#include <stdexcept>
#include <vector>

#if defined (EIGEN_CORE_MODULE_H) || defined (INCLUDE_NLOHMANN_JSON_HPP_)
 #error "This has to come before Eigen and the JSON library"
#endif

namespace ek::capture
{
[[noreturn]] inline void misfit() { throw std::runtime_error ("sizes in the capture don't fit each other"); }

/** Takes the place of the plain iterator with which the library reads the numbers of a network. */
class Reader
{
public:
    explicit Reader (std::vector<float>& v) : at (v.data()), end (v.data() + v.size()) {}
    float operator*() const
    {
        if (at == end) throw std::runtime_error ("the capture is cut short");
        return *at;
    }
    Reader operator++ (int)
    {
        const auto was = *this;
        if (at != end) ++at;
        else           throw std::runtime_error ("the capture is cut short");
        return was;
    }
    bool operator== (const std::vector<float>::iterator&) const { return at == end; } // only ever asked of the end
    bool operator!= (const std::vector<float>::iterator&) const { return at != end; }

private:
    const float *at, *end;
};
} // namespace ek::capture

#define eigen_assert(x) ((x) ? (void) 0 : ek::capture::misfit())
#define JSON_ASSERT(x) ((x) ? (void) 0 : ek::capture::misfit()) // such as something that isn't there
