// The network's C++ engine: transforms and arithmetic, agreement with the training code (Tests/Data, written by
// `python -m zgml.export --test` in 64 bit), latency, neutrality, real-time behaviour.
#include "DSP/Neural/NeuralStage.h"
#include "DSP/ZSCA/ZscaProcessor.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>

using namespace zygote::dsp;

namespace
{
    std::vector<char> fileBytes (const std::string& name)
    {
        std::ifstream f (std::string (ZYGOTE_TEST_DATA) + "/" + name, std::ios::binary);
        return { std::istreambuf_iterator<char> (f), std::istreambuf_iterator<char>() };
    }

    /** "test": every part of the network; "plain": none of the optional ones, and thresholds that come one step late. */
    std::shared_ptr<const NeuralModel> testModel (const std::string& name = "test")
    {
        const auto b = fileBytes ("neural_" + name + ".zgn");
        std::string error;
        auto m = NeuralModel::read (b.data(), b.size(), error);
        INFO (error);
        REQUIRE (m != nullptr);
        return m;
    }

    struct Expected
    {
        TensorFile file;
        explicit Expected (const std::string& name)
        {
            const auto bytes = fileBytes ("neural_" + name + ".zgt");
            std::string error;
            const bool good = file.read (bytes.data(), bytes.size(), "ZGT1", error);
            INFO (error);
            REQUIRE (good);
        }
        const TensorFile::Tensor& operator[] (const std::string& n) const { return file.tensors.at (n); }
    };

    /** rms of the difference relative to the rms of b. */
    template <typename A, typename B>
    double distance (const A* a, const B* b, std::size_t n)
    {
        double d = 0.0, s = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            d += std::pow ((double) a[i] - (double) b[i], 2.0);
            s += std::pow ((double) b[i], 2.0);
        }
        return std::sqrt (d / std::max (s, 1.0e-30));
    }

    NeuralSettings settingsFor (NeuralMode mode, int option)
    {
        NeuralSettings s;
        s.mode = mode;
        s.lookahead = s.quality = option;
        s.rangeDb = 400.0; // nothing remains behind a closed gate, as in the test data
        return s;
    }

    std::vector<double> noise (std::size_t n, double level, unsigned seed = 1)
    {
        std::mt19937 g (seed);
        std::normal_distribution<double> d (0.0, level);
        std::vector<double> x (n);
        for (auto& v : x)
            v = d (g);
        return x;
    }
} // namespace

TEST_CASE ("Neural: real FFT against the definition", "[neural]")
{
    for (int n : { 64, 128, 256, 1024, 2048, 4096 })
    {
        RealFft fft;
        fft.prepare (n);
        const auto d = noise ((std::size_t) n, 1.0, (unsigned) n);
        std::vector<float> x ((std::size_t) n), re ((std::size_t) (n / 2 + 1)), im = re, y ((std::size_t) n);
        std::transform (d.begin(), d.end(), x.begin(), [] (double v) { return (float) v; });
        fft.forward (x.data(), re.data(), im.data());
        double worst = 0.0;
        for (int k = 0; k <= n / 2; k += std::max (1, n / 64))
        {
            std::complex<double> s = 0.0;
            for (int i = 0; i < n; ++i)
                s += (double) x[(std::size_t) i] * std::polar (1.0, -2.0 * kPi * ((double) k * i / n - std::floor ((double) k * i / n)));
            worst = std::max (worst, std::abs (s - std::complex<double> (re[(std::size_t) k], im[(std::size_t) k])));
        }
        fft.inverse (re.data(), im.data(), y.data());
        INFO ("size " << n);
        CHECK (worst / std::sqrt (n) < 2.0e-6);
        CHECK (distance (y.data(), x.data(), x.size()) < 1.0e-6);
    }
}

TEST_CASE ("Neural: the FFT stays quiet far from a loud tone", "[neural]")
{
    for (int n : { 256, 1024, 2048, 4096 })
    {
        RealFft fft;
        fft.prepare (n);
        std::vector<float> x ((std::size_t) n), re ((std::size_t) (n / 2 + 1)), im = re;
        for (int i = 0; i < n; ++i)
            x[(std::size_t) i] = (float) (std::sin (kPi * (i + 0.5) / n) * std::sin (2.0 * kPi * 7.3 * i / n));
        fft.forward (x.data(), re.data(), im.data());
        double worst = 0.0;
        for (int k = n / 8; k <= n / 2; k += n / 256)
        {
            std::complex<double> s = 0.0;
            for (int i = 0; i < n; ++i)
                s += (double) x[(std::size_t) i] * std::polar (1.0, -2.0 * kPi * (double) ((long long) k * i % n) / n);
            worst = std::max (worst, std::abs (s - std::complex<double> (re[(std::size_t) k], im[(std::size_t) k])));
        }
        const double db = 20.0 * std::log10 (worst / (n / 4.0));
        std::printf ("FFT %d: error above n / 8 %.0f dB re the tone\n", n, db);
        CHECK (db < -135.0);
    }
}

TEST_CASE ("Neural: vector functions", "[neural]")
{
    double e = 0.0, l = 0.0, s = 0.0, t = 0.0;
    for (int i = -4000; i <= 4000; ++i)
    {
        const float x = (float) i * 0.02f, p = std::pow (10.0f, (float) i * 0.004f);
        e = std::max (e, std::abs (neural::exp1 (x) / std::exp ((double) x) - 1.0));
        l = std::max (l, std::abs (neural::first (neural::log4 (_mm_set1_ps (p))) - std::log ((double) p)) / (1.0 + std::abs (std::log ((double) p))));
        s = std::max (s, std::abs (neural::logistic1 (x) - 1.0 / (1.0 + std::exp (-(double) x))));
        __m128 a, b;
        neural::sinCos4 (_mm_set1_ps (x), a, b);
        t = std::max ({ t, std::abs (neural::first (a) - std::sin ((double) x)), std::abs (neural::first (b) - std::cos ((double) x)) });
    }
    CHECK (e < 3.0e-7);
    CHECK (l < 3.0e-7);
    CHECK (s < 2.0e-7);
    CHECK (t < 1.0e-6);
}

TEST_CASE ("Neural: products are bit-identical in SSE2 and AVX", "[neural]")
{
    neural::Dense d;
    std::mt19937 g (4);
    std::normal_distribution<float> n (0.0f, 1.0f);
    d.fill (48, 72, [&] (int, int) { return n (g); });
    std::vector<float> x (48), a (72), b (72), c (72, 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = i % 3 == 0 ? 0.0f : n (g);
    simd::setAvxEnabled (false);
    d.apply (x.data(), a.data());
    simd::setAvxEnabled (true);
    d.apply (x.data(), b.data());
    CHECK (a == b);
    CHECK (a != c);
}

TEST_CASE ("Neural: damaged models are refused", "[neural]")
{
    auto b = fileBytes ("neural_test.zgn");
    std::string error;
    REQUIRE (NeuralModel::read (b.data(), b.size(), error) != nullptr);
    b[b.size() / 2] ^= 1;
    CHECK (NeuralModel::read (b.data(), b.size(), error) == nullptr);
    CHECK (error == "the model is damaged");
    CHECK (NeuralModel::read (b.data(), 10, error) == nullptr);
    CHECK (NeuralModel::read (nullptr, 0, error) == nullptr);

    // files whose checksum is right and whose content is not
    const auto spoilt = [&error] (const std::string& from, const std::string& to, bool number = false)
    {
        auto f = fileBytes ("neural_test.zgn");
        if (number)
        {
            const float none = std::numeric_limits<float>::quiet_NaN();
            std::memcpy (f.data() + f.size() - 400, &none, 4);
        }
        else
        {
            const auto at = std::search (f.begin(), f.end(), from.begin(), from.end());
            REQUIRE (at != f.end());
            std::copy (to.begin(), to.end(), at);
        }
        std::uint64_t h = 14695981039346656037ull;
        for (std::size_t i = 0; i + 8 < f.size(); ++i)
            h = (h ^ (unsigned char) f[i]) * 1099511628211ull;
        std::memcpy (f.data() + f.size() - 8, &h, 8);
        return NeuralModel::read (f.data(), f.size(), error) == nullptr;
    };
    for (const char* name : { "side1.weight", "side2.weight", "blocks.0.M1", "presence.weight", "fine.f1.weight", "volume.0.weight", "near", "power" })
    {
        const std::string n = std::string ("\"name\":\"") + name + "\"";
        auto other = n;
        other[8] = 'Q'; // the first letter of the name
        INFO (name);
        CHECK (spoilt (n, other));
        CHECK (error.find (name) != std::string::npos);
    }
    CHECK (spoilt ("\"blocks\":3", "\"blocks\":9"));
    CHECK (spoilt ("\"channels\":32", "\"channels\":33"));
    CHECK (spoilt ("", "", true));
    CHECK (error == "the model contains numbers that are none");
}

TEST_CASE ("Neural: the engine gives the answers of the training code", "[neural]")
{
  for (const std::string name : { "test", "plain" })
  {
    const Expected want (name);
    const auto model = testModel (name);
    const auto& x = want["sound"];
    const auto n = x.count();
    const int steps = want["level"].shape[0];
    for (int option = 0; option < neural::kLiveOptions; ++option)
    {
        NeuralStage stage;
        stage.setModel (model);
        stage.prepare (48000.0, 2);
        stage.set (settingsFor (NeuralMode::Live, option));
        stage.beginAfter (7); // the first window of the training code holds 1024 samples: it ends with the eighth hop
        std::vector<double> y (n);
        double level = 0.0, side = 0.0, odds = 0.0, voice = 0.0;
        for (std::size_t i = 0; i < n; ++i)
        {
            y[i] = (double) x.data[i];
            stage.process (&y[i], 1);
            if ((i + 1) % 128 != 0 || i < 1024)
                continue;
            const int hop = (int) ((i + 1) / 128) - 8;     // hop m of the training code
            const auto& net = stage.network();
            if (hop % 2 == 1)
            {
                const auto t = (std::size_t) (hop / 2);
                level = std::max (level, distance (net.bandLevels(), want["level"].data + t * 32, 32));
                side = std::max (side, distance (net.sideInputs(), want["side"].data + t * 176, 176));
                const auto known = model->late != 0 && t > 0 ? t - 1 : t; // LIVE spreads the work of such a network: a step is ready when the next one begins
                voice = std::max (voice, distance (net.voice().data(), want["voice"].data + known * 2, 2));
            }
            for (int b = 0; b < 32; ++b)
                for (int head = 0; head < neural::kLiveHeads; ++head)
                    odds = std::max (odds, (double) std::abs (net.odds (head)[b] - want["odds"].data[(std::size_t) (((hop - 1) * 32 + b) * neural::kLiveHeads + head)]));
        }
        const auto& live = want["live" + std::to_string (option)];
        const int delay = neural::kLive[option].delay;
        const auto from = (std::size_t) (1024 + 6 * 128 + (delay + 127) / 128 * 128); // the filters change at multiples of a hop
        INFO ("look-ahead " << delay << " samples, " << steps << " steps");
        const double sound = distance (y.data() + from, live.data, std::min (live.count(), n - from));
        for (int i = 0; i < 256 * model->late; ++i) // the last step is finished by the next one
        {
            double v = 0.001 * (i % 7);
            stage.process (&v, 1);
        }
        const double tokens = distance (stage.network().tokens(), want["tokens"].data, want["tokens"].count());
        std::printf ("%s, LIVE %d samples: level %.1e side %.1e tokens %.1e odds %.1e voice %.1e sound %.1e\n", name.c_str(), delay, level, side, tokens, odds, voice, sound);
        CHECK (level < 1.0e-6);
        CHECK (side < 5.0e-5);
        CHECK (voice < 5.0e-5);
        CHECK (odds < 2.0e-4);
        CHECK (sound < 5.0e-6);
        CHECK (tokens < 1.0e-5);
    }
    for (int option = 0; option < neural::kStudioOptions; ++option)
    {
        NeuralStage stage;
        stage.setModel (model);
        stage.prepare (48000.0, 2);
        const auto settings = settingsFor (NeuralMode::Studio, option);
        stage.set (settings);
        stage.beginAfter (7);
        std::vector<double> y (n);
        for (std::size_t i = 0; i < n; ++i)
        {
            y[i] = (double) x.data[i];
            stage.process (&y[i], 1);
        }
        const auto& s = want["studio" + std::to_string (option)];
        const auto& lines = want["lines" + std::to_string (option)];
        const auto latency = (std::size_t) stage.latencyFor (settings), begin = (std::size_t) (128 + 512 + 1024); // from here on three frames overlap
        const auto count = std::min (n - begin - latency, s.count() - 2 * 1024);
        INFO ("STUDIO, latency " << latency);
        CHECK (latency == (option == 0 ? 2048u : 4096u));
        const double sound = distance (y.data() + begin + latency, s.data + 1024, count);
        const double odds = distance (stage.studioStage().lineOdds(), lines.data + (std::size_t) (lines.shape[0] - 1) * 342, 342);
        const double deep = distance (stage.network().deepTokens(), want["deep"].data, want["deep"].count());
        std::printf ("%s, STUDIO %d samples: deep tokens %.1e odds of the lines %.1e sound %.1e\n", name.c_str(), (int) latency, deep, odds, sound);
        CHECK (deep < 1.0e-5);
        CHECK (sound < 5.0e-6);
        CHECK (odds < 1.0e-5);
    }
  }
}

TEST_CASE ("Neural: the work of a step is spread evenly between two steps", "[neural]")
{
    // A network whose gates use the thresholds of the step before: LIVE and the same network computed at once give the same gates.
    const auto model = testModel ("plain");
    REQUIRE (model->late == 1);
    for (double fs : { 48000.0, 96000.0 })
    {
        NeuralNet whole, spread;
        whole.prepare (model, fs);
        spread.prepare (model, fs);
        const int hop = neural::kHop * whole.factor(), window = neural::kLong * whole.factor();
        const int slices = 12 * model->depth;
        CHECK (slices * spread.pace() <= 2 * hop);          // ready in time
        CHECK (slices * spread.pace() > hop);               // and not all at the beginning
        const auto x = noise ((std::size_t) (window + 60 * hop), 0.05, 12);
        std::vector<float> f (x.size());
        std::transform (x.begin(), x.end(), f.begin(), [] (double v) { return (float) v; });
        bool same = true;
        for (int h = 0; h < 60; ++h)
        {
            const float* sound = f.data() + h * hop;
            whole.hop (sound, window, h % 2 == 0);
            spread.hop (sound, window, h % 2 == 0, false, true);
            for (int o = 0; o < neural::kLiveHeads; ++o)
                same = same && std::equal (whole.odds (o), whole.odds (o) + neural::kBands, spread.odds (o));
            for (int i = 0; i < hop; i += spread.pace())
                if (h % 5 != 3)                              // sometimes nobody helps: the step is finished when it is due
                    spread.advance();
        }
        CHECK (same);
    }
}

TEST_CASE ("Neural: the filter has the gains it was asked for, whatever its delay", "[neural]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int option = 0; option < neural::kLiveOptions; ++option)
        {
            ShapeFilter filter;
            filter.prepare (fs, 1);
            filter.restart (option);
            float g[neural::kBands];
            const auto c = BandShares::centres();
            for (int b = 0; b < neural::kBands; ++b) // a gentle curve: 0 to -12 dB
                g[b] = (float) (-0.69 * (1.0 + std::sin (0.45 * b)));
            filter.set (g);
            double worst = 0.0;
            for (int b = 3; b < 30; ++b)
            {
                std::complex<double> h = 0.0;
                for (int i = 0; i < filter.length(); ++i)
                    h += (double) filter.newest()[i] * std::polar (1.0, -2.0 * kPi * c[(std::size_t) b] * i / NeuralNet::nominalRate (fs));
                worst = std::max (worst, std::abs (20.0 * std::log10 (std::abs (h)) - 8.685889638 * g[b]));
            }
            INFO (fs << " Hz, option " << option << ", worst " << worst << " dB");
            CHECK (worst < 0.35); // (between two lines of the transform the curve bends)
        }
}

TEST_CASE ("Neural: a start in the middle of a noise is as good as a start with a full window", "[neural]")
{
    // The first windows hold a few samples only. What the network concludes from them must not remain: a floor that begins too low rises slowly.
    const auto model = testModel();
    const auto x = noise (48000, 0.02, 9);
    std::array<std::vector<float>, 2> odds;
    for (int k = 0; k < 2; ++k)
    {
        NeuralStage stage;
        stage.setModel (model);
        stage.prepare (48000.0, 1);
        stage.set (settingsFor (NeuralMode::Live, 1));
        if (k == 1)
            stage.beginAfter (8); // the first step then hears the very window that ends the start of the other one
        for (std::size_t i = 0; i < 128 * 40; ++i)
        {
            double v = x[i];
            stage.process (&v, 1);
        }
        odds[(std::size_t) k].assign (stage.network().odds (1), stage.network().odds (1) + neural::kBands);
    }
    double worst = 0.0;
    for (std::size_t b = 0; b < odds[0].size(); ++b)
        worst = std::max (worst, (double) std::abs (odds[0][b] - odds[1][b]));
    std::printf ("start in the middle of a noise: odds after 0.1 s differ by %.3f at most\n", worst);
    CHECK (worst < 0.05); // (only the level one hop before the start is known in one case and not in the other)
}

TEST_CASE ("Neural: the pitch is found at the same place at 48, 96 and 192 kHz", "[neural]")
{
    const auto model = testModel();
    std::array<int, 3> peak {};
    const std::array<double, 3> rates { 48000.0, 96000.0, 192000.0 };
    for (std::size_t k = 0; k < rates.size(); ++k)
    {
        NeuralStage stage;
        stage.setModel (model);
        stage.prepare (rates[k], 1);
        stage.set (settingsFor (NeuralMode::Live, 0));
        for (int i = 0; i < (int) (0.3 * rates[k]); ++i)
        {
            double v = 0.0;
            for (int h = 1; h < 20; ++h)
                v += 0.05 * std::sin (2.0 * kPi * 171.0 * h * i / rates[k]);
            stage.process (&v, 1);
        }
        const float* lags = stage.network().sideInputs() + neural::kLines;
        peak[k] = (int) (std::max_element (lags + 5, lags + neural::kLags) - lags); // (the first ones still belong to the peak at zero)
    }
    CAPTURE (peak);
    for (int p : peak)
        CHECK (p == peak[0]);
}

TEST_CASE ("Neural: 44.1 kHz is heard as a faster 48 kHz: the same samples get the same gates, bit for bit", "[neural]")
{
    // Everything that the network relates to each other (bands, lines, periods, steps) is then as in training. The test holds for the memory of
    // the floors as well: there is a digital silence between two clips.
    const auto model = testModel();
    for (double fs : { 48000.0, 96000.0, 192000.0 })
        for (auto mode : { NeuralMode::Live, NeuralMode::Studio })
        {
            std::array<NeuralStage, 2> stages;
            for (std::size_t k = 0; k < 2; ++k)
            {
                stages[k].setModel (model);
                stages[k].prepare (k == 0 ? fs : fs * 0.91875, 1);
                auto s = settingsFor (mode, 1);
                s.underVoice = 1.0; // (what depends on the smoothed probability of a voice is timed in seconds)
                stages[k].set (s);
            }
            const auto n = (std::size_t) (1.5 * fs), settled = (std::size_t) (0.4 * fs); // the range comes in within 0.2 s, in seconds as well
            const auto x = noise (n, 0.01, 21);
            std::size_t different = 0;
            double loudest = 0.0;
            for (std::size_t i = 0; i < n; ++i)
            {
                const bool cut = i > (std::size_t) (0.9 * fs) && i < (std::size_t) (1.1 * fs);
                const double q = cut ? 0.0 : x[i] + 0.2 * std::sin (2.0 * kPi * 171.0 * (double) i / fs) * (i % (std::size_t) (0.3 * fs) < (std::size_t) (0.1 * fs) ? 1.0 : 0.0);
                double a = q, b = q;
                stages[0].process (&a, 1);
                stages[1].process (&b, 1);
                different += i > settled && a != b ? 1u : 0u;
                loudest = std::max (loudest, std::abs (a));
            }
            INFO (fs << " Hz, mode " << (int) mode << ", different samples " << different << ", loudest " << loudest);
            CHECK (different == 0);
            CHECK (loudest > 0.01); // (the gates are not simply shut)
        }
}

TEST_CASE ("Neural: noise floors survive clips with fades and digital silence between them", "[neural]")
{
    const auto model = testModel();
    const double fs = 48000.0;
    const auto x = noise ((std::size_t) (8.0 * fs), 0.003, 3);
    for (double fade : { 0.0, 0.3, 1.0 })
        for (auto mode : { NeuralMode::Live, NeuralMode::Studio })
        {
            std::array<NeuralStage, 2> stages;
            for (auto& s : stages)
            {
                s.setModel (model);
                s.prepare (fs, 1);
                s.set (settingsFor (mode, 0));
            }
            for (std::size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / fs; // a clip ends at 5 s, the next one begins at 5.5 s
                const double g = t < 5.0 ? (fade > 0.0 ? std::clamp ((5.0 - t) / fade, 0.0, 1.0) : 1.0) : t < 5.5 ? 0.0 : fade > 0.0 ? std::clamp ((t - 5.5) / fade, 0.0, 1.0) : 1.0;
                double a = x[i], b = t >= 5.0 && t < 5.5 ? 0.0 : g * x[i];
                stages[0].process (&a, 1);
                stages[1].process (&b, 1);
            }
            double trunk = 0.0, lines = 0.0;
            for (int b = 2; b < 30; ++b)
                for (int k = 5; k < 8; ++k)
                    trunk += (stages[1].network().levels()[b * model->references + k] - stages[0].network().levels()[b * model->references + k]) / (28.0 * 3.0);
            for (int k = 8; k < neural::kFineLines; ++k)
                for (int j = 0; j < 2; ++j)
                    lines += (stages[1].studioStage().lineLevels()[k * 4 + j] - stages[0].studioStage().lineLevels()[k * 4 + j]) / (2.0 * (neural::kFineLines - 8));
            INFO ("fade " << fade << " s, mode " << (int) mode << ": floors of the bands " << trunk << " dB, of the lines " << lines << " dB off");
            CHECK (std::abs (trunk) < 3.0);
            CHECK ((mode == NeuralMode::Live || std::abs (lines) < 3.0));
        }
}

TEST_CASE ("Neural: nobody speaks in digital silence, and a broken sample does not stay", "[neural]")
{
    const auto model = testModel();
    for (auto mode : { NeuralMode::Live, NeuralMode::Studio })
    {
        NeuralStage stage;
        stage.setModel (model);
        stage.prepare (48000.0, 2);
        stage.set (settingsFor (mode, 0));
        const auto x = noise (48000, 0.05, 6);
        double last = 1.0;
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            double v[2] { i == 24000 ? 3.0e38 : x[i], x[i] };
            stage.process (v, 2);
            last = v[0];
            if (i > 36000)
                REQUIRE (std::isfinite (v[0]));
        }
        CHECK (std::abs (last) < 10.0);
        for (int i = 0; i < 24000; ++i)
        {
            double v[2] {};
            stage.process (v, 2);
        }
        CHECK (stage.voice() < 0.01f);
        CHECK (stage.voiceSoon() < 0.01f);
        CHECK (stage.breath() < 0.01f);
    }
    GateWish w;
    w.least = 0.1f;
    w.extra = 0.1f;
    CHECK (w.shut() == 0.1f); // a breath behind a closed gate is as soft as the range says, not twice as soft
}

TEST_CASE ("Neural: open gates pass every sample unchanged, with exactly the reported latency", "[neural]")
{
    const auto model = testModel();
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int option = 0; option < neural::kLiveOptions; ++option)
        {
            NeuralStage stage;
            stage.setModel (model);
            stage.prepare (fs, 2);
            auto s = settingsFor (NeuralMode::Live, option);
            s.rangeDb = 0.0; // a closed gate attenuates by nothing
            stage.set (s);
            const auto x = noise (20000, 0.1);
            const auto d = (std::size_t) stage.latencyFor (s);
            CHECK (d == (std::size_t) (neural::kLive[option].delay * NeuralNet::factorFor (fs)));
            bool same = true;
            std::vector<double> y (x.size());
            for (std::size_t i = 0; i < x.size(); ++i)
            {
                double v[2] { x[i], -0.5 * x[i] };
                stage.process (v, 2);
                same = same && (i < d || (v[0] == x[i - d] && v[1] == -0.5 * x[i - d]));
            }
            INFO (fs << " Hz, option " << option);
            CHECK (same);
        }
}

TEST_CASE ("Neural: nothing is allocated while the network runs; other rates, silence and cancelling channels", "[neural]")
{
    const auto model = testModel();
    for (double fs : { 44100.0, 48000.0, 88200.0, 192000.0 })
        for (auto mode : { NeuralMode::Live, NeuralMode::Studio })
        {
            NeuralStage stage;
            stage.setModel (model);
            stage.prepare (fs, 8);
            auto s = settingsFor (mode, 1);
            s.rangeDb = 24.0;
            s.underVoice = 0.5;
            s.breath = 0.5;
            stage.set (s);
            const auto n = (std::size_t) (0.6 * fs);
            const auto x = noise (n, 0.05);
            double loudest = 0.0;
            bool finite = true;
            zygote::test::ScopedAllocationCounter counter;
            for (std::size_t i = 0; i < n; ++i)
            {
                const double q = i > n / 3 && i < n / 2 ? 0.0 : x[i]; // a stretch of digital silence
                double v[8] { q, -q, 0.0, q, 0.0, 0.0, 0.0, 0.0 };
                stage.process (v, 8);
                for (double a : v)
                {
                    finite = finite && std::isfinite (a);
                    loudest = std::max (loudest, std::abs (a));
                }
            }
            const auto allocations = counter.allocations();
            INFO (fs << " Hz, mode " << (int) mode);
            CHECK (allocations == 0);
            CHECK (finite);
            CHECK (loudest < 1.0);
        }
}

namespace
{
    /** Two channels of noise with a tone, through the whole processor in uneven blocks. */
    struct Rendered
    {
        std::vector<float> left, right, telemetry;
        int latency = 0;
    };

    Rendered renderWith (const ZscaParameters& p, std::shared_ptr<const NeuralModel> model, int n = 48000, const std::vector<float>* key = nullptr)
    {
        ZscaProcessor z;
        z.setNeuralModel (std::move (model));
        z.setParameters (p);
        z.prepare (48000.0, 512, 2);
        Rendered r;
        const auto x = noise ((std::size_t) n, 0.02, 5);
        for (int i = 0; i < n; ++i)
        {
            const double tone = (i / 9600) % 2 == 0 ? 0.2 * std::sin (2.0 * kPi * 220.0 * i / 48000.0) : 0.0;
            r.left.push_back ((float) (x[(std::size_t) i] + tone));
            r.right.push_back ((float) (0.5 * x[(std::size_t) i] - tone));
        }
        r.telemetry.assign ((std::size_t) (n * kTelNumColumns), 0.0f);
        for (int at = 0, k = 0; at < n; ++k)
        {
            const int len = std::min (n - at, 1 + (k * 37) % 400);
            float* ch[2] { r.left.data() + at, r.right.data() + at };
            const float* side[1] { key != nullptr ? key->data() + at : nullptr };
            z.process (ch, 2, key != nullptr ? side : nullptr, key != nullptr ? 1 : 0, len, r.telemetry.data() + (std::size_t) (at * kTelNumColumns));
            at += len;
        }
        r.latency = z.getLatencySamples();
        return r;
    }

    std::vector<float> inputOf (int n)
    {
        std::vector<float> l;
        const auto x = noise ((std::size_t) n, 0.02, 5);
        for (int i = 0; i < n; ++i)
            l.push_back ((float) (x[(std::size_t) i] + ((i / 9600) % 2 == 0 ? 0.2 * std::sin (2.0 * kPi * 220.0 * i / 48000.0) : 0.0)));
        return l;
    }
} // namespace

TEST_CASE ("Neural: switched off, the processor is what it was", "[neural][zsca]")
{
    for (auto mode : { LatencyMode::Standard, LatencyMode::Compact, LatencyMode::CompactTp, LatencyMode::Zero })
        for (bool fixed : { false, true })
        {
            ZscaParameters p;
            p.latencyMode = mode;
            p.fixedLatency = fixed;
            p.expander.enabled = true;
            p.gate.voiceFocus = 0.7;
            const auto without = renderWith (p, nullptr, 20000), with = renderWith (p, testModel(), 20000);
            CHECK (without.left == with.left);
            CHECK (without.right == with.right);
            CHECK (without.latency == with.latency);
            p.neural.mode = NeuralMode::Live; // asked for, but no model is installed
            const auto asked = renderWith (p, nullptr, 20000);
            CHECK (asked.left == without.left);
            CHECK (asked.latency == without.latency);
        }
}

TEST_CASE ("Neural: latency of the processor, bypass and delta listen stay aligned", "[neural][zsca]")
{
    const auto model = testModel();
    const int n = 40000;
    const auto x = inputOf (n);
    struct Case
    {
        NeuralMode mode;
        int option, latency;
    };
    for (const auto& c : { Case { NeuralMode::Live, 0, 0 }, Case { NeuralMode::Live, 1, 64 }, Case { NeuralMode::Live, 4, 512 }, Case { NeuralMode::Studio, 0, 2048 }, Case { NeuralMode::Studio, 1, 4096 } })
        for (bool fixed : { false, true })
        {
            INFO ("mode " << neuralModeName (c.mode) << ", option " << c.option << (fixed ? ", fixed latency" : ""));
            ZscaParameters p;
            p.fixedLatency = fixed;
            const int plain = renderWith (p, model, 1000).latency;
            p.neural.mode = c.mode;
            p.neural.lookahead = p.neural.quality = c.option;
            p.bypass = true;
            const auto dry = renderWith (p, model, n);
            CHECK (dry.latency == plain + c.latency);
            bool same = true;
            for (int i = dry.latency; i < n; ++i)
                same = same && dry.left[(std::size_t) i] == x[(std::size_t) (i - dry.latency)];
            CHECK (same);

            // the gate alone: what comes out plus what it took away is what went in
            p.bypass = false;
            p.gate.enabled = p.expander.enabled = p.limiter.enabled = false;
            const auto out = renderWith (p, model, n);
            p.deltaListen = DeltaListen::Total;
            const auto delta = renderWith (p, model, n);
            double worst = 0.0, taken = 0.0;
            for (int i = out.latency + 4800; i < n; ++i)
            {
                worst = std::max (worst, std::abs ((double) out.left[(std::size_t) i] + delta.left[(std::size_t) i] - x[(std::size_t) (i - out.latency)]));
                taken = std::max (taken, (double) std::abs (delta.left[(std::size_t) i]));
            }
            CHECK (worst < 1.0e-6);
            CHECK (taken > 1.0e-3);
        }
}

TEST_CASE ("Neural: an external key waits for the neural gate", "[neural][zsca]")
{
    const int n = 40000;
    std::vector<float> key ((std::size_t) n, 0.0f);
    for (int i = 16000; i < 26000; ++i)
        key[(std::size_t) i] = (float) (0.3 * std::sin (2.0 * kPi * 500.0 * i / 48000.0));
    ZscaParameters p;
    p.sidechain = SidechainSource::External;
    p.gate.thresholdDb = -30.0;
    const auto opened = [&] (const ZscaParameters& q)
    {
        const auto r = renderWith (q, testModel(), n, &key);
        for (int i = 8000; i < n; ++i)
            if (r.telemetry[(std::size_t) (i * kTelNumColumns + kTelGateGain)] > -3.0f)
                return i;
        return -1;
    };
    const int plain = opened (p);
    p.neural.mode = NeuralMode::Studio;
    REQUIRE (plain > 0);
    CHECK (opened (p) - plain == 2048);
}

TEST_CASE ("Neural: modes may change while audio runs", "[neural][zsca]")
{
    ZscaProcessor z;
    z.setNeuralModel (testModel());
    ZscaParameters p;
    z.setParameters (p);
    z.prepare (48000.0, 256, 2);
    const auto x = noise (256 * 400, 0.05, 8);
    bool finite = true;
    double loudest = 0.0;
    std::size_t allocations = 0;
    {
        zygote::test::ScopedAllocationCounter counter;
        for (int k = 0; k < 400; ++k)
        {
            p.neural.mode = (NeuralMode) ((k / 20) % 3);
            p.neural.lookahead = (k / 7) % 5;
            p.neural.quality = (k / 60) % 2;
            p.neural.rangeDb = (k % 50);
            z.setParameters (p);
            float l[256], r[256];
            for (int i = 0; i < 256; ++i)
                l[i] = r[i] = (float) x[(std::size_t) (k * 256 + i)];
            float* ch[2] { l, r };
            z.process (ch, 2, nullptr, 0, 256);
            for (float v : l)
            {
                finite = finite && std::isfinite (v);
                loudest = std::max (loudest, (double) std::abs (v));
            }
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
    CHECK (finite);
    CHECK (loudest < 1.0);
}

TEST_CASE ("Neural: changes of mode and latency are silent, not clicks", "[neural][zsca]")
{
    ZscaProcessor z;
    z.setNeuralModel (testModel());
    ZscaParameters p;
    p.gate.enabled = p.expander.enabled = p.limiter.enabled = false;
    p.neural.rangeDb = 0.0;
    z.setParameters (p);
    z.prepare (48000.0, 64, 2);
    const double w = 2.0 * kPi * 100.0 / 48000.0;
    double before = 0.0, worst = 0.0;
    std::size_t n = 0;
    const std::array<std::pair<NeuralMode, int>, 9> plan { { { NeuralMode::Off, 0 }, { NeuralMode::Live, 0 }, { NeuralMode::Live, 4 }, { NeuralMode::Studio, 1 }, { NeuralMode::Live, 1 },
                                                             { NeuralMode::Off, 0 }, { NeuralMode::Studio, 0 }, { NeuralMode::Studio, 1 }, { NeuralMode::Off, 0 } } };
    for (const auto& [mode, option] : plan)
    {
        p.neural.mode = mode;
        p.neural.lookahead = p.neural.quality = option;
        z.setParameters (p);
        for (int k = 0; k < 300; ++k)
        {
            float l[64], r[64];
            for (int i = 0; i < 64; ++i, ++n)
                l[i] = r[i] = (float) (0.25 * std::sin (w * (double) n));
            float* ch[2] { l, r };
            z.process (ch, 2, nullptr, 0, 64);
            for (float v : l)
            {
                worst = std::max (worst, std::abs ((double) v - before));
                before = (double) v;
            }
        }
    }
    INFO ("largest step " << worst << ", that of the tone itself " << 0.25 * w);
    CHECK (worst < 2.0 * 0.25 * w);
}

TEST_CASE ("Neural: nothing of an old position is heard after a stop or after the gate was off", "[neural][zsca]")
{
    for (int channels : { 1, 2 })
        for (bool stop : { true, false })
        {
            ZscaProcessor z;
            z.setNeuralModel (testModel());
            ZscaParameters p;
            p.gate.enabled = p.expander.enabled = p.limiter.enabled = false;
            p.neural.mode = NeuralMode::Studio;
            p.neural.rangeDb = 0.0;
            z.setParameters (p);
            z.prepare (48000.0, 64, channels);
            const auto run = [&] (int blocks, double level)
            {
                double loudest = 0.0;
                for (int k = 0; k < blocks; ++k)
                {
                    float l[64], r[64];
                    for (int i = 0; i < 64; ++i)
                        l[i] = r[i] = (float) (level * std::sin (0.05 * (k * 64 + i)));
                    float* ch[2] { l, r };
                    z.process (ch, channels, nullptr, 0, 64);
                    for (float v : l)
                        loudest = std::max (loudest, (double) std::abs (v));
                }
                return loudest;
            };
            CHECK (run (400, 0.3) > 0.2);
            if (stop)
                z.flush();
            else
            {
                p.neural.mode = NeuralMode::Off;
                z.setParameters (p);
                run (300, 0.0);
                p.neural.mode = NeuralMode::Studio;
                z.setParameters (p);
            }
            INFO (channels << " channels, " << (stop ? "stop and start" : "off and on"));
            CHECK (run (300, 0.0) < 1.0e-6);
        }
}
