#include "ggmorse/ggmorse.h"

#include "ggmorse-common.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace {

constexpr float kSampleRate_hz = GGMorse::kBaseSampleRate;
constexpr float kVolume = 0.5f;

const char * kDefaultText =
    "CQ CQ DE W1AW W1AW K "
    "W1AW DE N0CALL GE UR RST 599 5NN NAME TOM TOM QTH SEATTLE "
    "RIG IC7300 100W ANT DIPOLE HW? "
    "N0CALL DE W1AW FB TOM TNX ES HI HI 73 SK";

std::vector<float> parseList(const std::string & s) {
    std::vector<float> res;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t end = s.find(',', pos);
        if (end == std::string::npos) end = s.size();
        res.push_back(std::stof(s.substr(pos, end - pos)));
        pos = end + 1;
    }

    return res;
}

// upper case, single spaces
std::string normalize(const std::string & text) {
    std::string res;
    for (auto c : text) {
        if (std::isspace(c)) {
            if (!res.empty() && res.back() != ' ') res += ' ';
        } else {
            res += (char) std::toupper(c);
        }
    }
    if (!res.empty() && res.back() == ' ') res.pop_back();

    return res;
}

int editDistance(const std::string & a, const std::string & b) {
    std::vector<int> prev(b.size() + 1);
    std::vector<int> cur(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) prev[j] = j;

    for (size_t i = 1; i <= a.size(); ++i) {
        cur[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            cur[j] = std::min(std::min(prev[j] + 1, cur[j - 1] + 1), prev[j - 1] + (a[i - 1] != b[j - 1]));
        }
        std::swap(prev, cur);
    }

    return prev[b.size()];
}

// add 2 s of silence before and 3 s after
std::vector<float> encode(const std::string & text, float speed_wpm, float frequency_hz) {
    GGMorse ggMorse({ kSampleRate_hz, kSampleRate_hz, GGMorse::kDefaultSamplesPerFrame, GGMORSE_SAMPLE_FORMAT_F32, GGMORSE_SAMPLE_FORMAT_F32 });
    ggMorse.setParametersEncode({ kVolume, frequency_hz, speed_wpm, speed_wpm });
    ggMorse.init(text.size(), text.data());

    std::vector<float> res(2*kSampleRate_hz, 0.0f);
    ggMorse.encode([&](const void * data, uint32_t nBytes) {
        const float * samples = (const float *) data;
        res.insert(res.end(), samples, samples + nBytes/sizeof(float));
    });
    res.resize(res.size() + 3*kSampleRate_hz, 0.0f);

    return res;
}

std::vector<float> addNoise(std::vector<float> samples, float snr_db, int seed) {
    const float tonePower = 0.5f*kVolume*kVolume;
    const float noisePower = tonePower/std::pow(10.0f, 0.1f*snr_db)*(0.5f*kSampleRate_hz/500.0f);

    std::mt19937 rng(seed);
    std::normal_distribution<float> noise(0.0f, std::sqrt(noisePower));
    for (auto & s : samples) s += noise(rng);

    return samples;
}

std::string decode(const std::vector<float> & samples, float frequency_hz, float speed_wpm, float squelchRatio) {
    GGMorse ggMorse({ kSampleRate_hz, kSampleRate_hz, GGMorse::kDefaultSamplesPerFrame, GGMORSE_SAMPLE_FORMAT_F32, GGMORSE_SAMPLE_FORMAT_F32 });

    auto parametersDecode = ggMorse.getDefaultParametersDecode();
    parametersDecode.frequency_hz = frequency_hz;
    parametersDecode.speed_wpm = speed_wpm;
    if (squelchRatio >= 0.0f) parametersDecode.squelchRatio = squelchRatio;
    ggMorse.setParametersDecode(parametersDecode);

    size_t offset = 0;
    ggMorse.decode([&](void * data, uint32_t nMaxBytes) {
        const size_t nSamples = nMaxBytes/sizeof(float);
        if (offset + nSamples > samples.size()) {
            return 0u;
        }

        std::memcpy(data, samples.data() + offset, nMaxBytes);
        offset += nSamples;

        return nMaxBytes;
    });

    GGMorse::TxRx rxData;
    ggMorse.takeRxData(rxData);

    return normalize(std::string(rxData.begin(), rxData.end()));
}

}

int main(int argc, char** argv) {
    fprintf(stderr, "Usage: %s [-tTEXT] [-wLIST] [-sLIST] [-nN] [-fN] [-p] [-qN] [-xN]\n", argv[0]);
    fprintf(stderr, "    -tTEXT - text to transmit (default: a short QSO)\n");
    fprintf(stderr, "    -wLIST - comma-separated speeds in words-per-minute, each in [5, 55] (default: 12,20,28,36)\n");
    fprintf(stderr, "    -sLIST - comma-separated SNRs in dB, tone power over noise power in 500 Hz (default: 20,6,3)\n");
    fprintf(stderr, "    -nN    - number of noise seeds per speed and SNR (default: 3)\n");
    fprintf(stderr, "    -fN    - frequency of the tone in Hz, N in [200, 1200] (default: 600)\n");
    fprintf(stderr, "    -p     - give the frequency and the speed to the decoder (default: auto)\n");
    fprintf(stderr, "    -qN    - squelch ratio of the decoder, 0 to disable (default: %g)\n", GGMorse::getDefaultParametersDecode().squelchRatio);
    fprintf(stderr, "    -xN    - decode N seconds of noise only and count the decoded characters\n");
    fprintf(stderr, "\n");

    auto argm = parseCmdArguments(argc, argv);

    if (argm.find("h") != argm.end()) {
        return 0;
    }

    const std::string text = argm.find("t") == argm.end() ? kDefaultText : argm["t"];
    const auto speeds_wpm = parseList(argm["w"].empty() ? "12,20,28,36" : argm["w"]);
    const auto snrs_db = parseList(argm["s"].empty() ? "20,6,3" : argm["s"]);
    const int nSeeds = argm["n"].empty() ? 3 : std::stoi(argm["n"]);
    const float frequency_hz = argm["f"].empty() ? 600.0f : std::stof(argm["f"]);
    const bool isKnown = argm.find("p") != argm.end();
    const float squelchRatio = argm["q"].empty() ? -1.0f : std::stof(argm["q"]);
    const float noiseOnly_s = argm["x"].empty() ? 0.0f : std::stof(argm["x"]);

    if (frequency_hz < 200.0f || frequency_hz > 1200.0f) {
        fprintf(stderr, "Invalid frequency\n");
        return -1;
    }

    for (auto speed_wpm : speeds_wpm) {
        if (speed_wpm < 5.0f || speed_wpm > 55.0f) {
            fprintf(stderr, "Invalid speed\n");
            return -1;
        }
    }

    if (nSeeds < 1) {
        fprintf(stderr, "Invalid number of seeds\n");
        return -1;
    }

    if (noiseOnly_s > 0.0f) {
        const std::vector<float> silence(noiseOnly_s*kSampleRate_hz, 0.0f);

        int nDecoded = 0;
        for (int seed = 1; seed <= nSeeds; ++seed) {
            printf("[+] Noise only, seed %d: ", seed);
            fflush(stdout);
            for (auto c : decode(addNoise(silence, 0.0f, seed), isKnown ? frequency_hz : -1.0f, -1.0f, squelchRatio)) {
                nDecoded += c != ' ';
            }
            printf("\n");
        }

        printf("\n[+] Decoded characters per minute of noise: %.1f\n", nDecoded/(nSeeds*noiseOnly_s/60.0f));

        return 0;
    }

    const std::string reference = normalize(text);
    if (reference.empty() || (int) text.size() > GGMorse::kMaxTxLength) {
        fprintf(stderr, "Invalid text\n");
        return -1;
    }

    std::vector<std::vector<float>> cer(speeds_wpm.size(), std::vector<float>(snrs_db.size(), 0.0f));

    for (size_t iw = 0; iw < speeds_wpm.size(); ++iw) {
        const auto clean = encode(text, speeds_wpm[iw], frequency_hz);

        for (size_t is = 0; is < snrs_db.size(); ++is) {
            for (int seed = 1; seed <= nSeeds; ++seed) {
                printf("[+] %g WPM, SNR %+g dB, seed %d: ", speeds_wpm[iw], snrs_db[is], seed);
                fflush(stdout);
                const auto decoded = decode(addNoise(clean, snrs_db[is], seed), isKnown ? frequency_hz : -1.0f, isKnown ? speeds_wpm[iw] : -1.0f, squelchRatio);
                printf("\n");

                cer[iw][is] += float(editDistance(decoded, reference))/reference.size()/nSeeds;
            }
        }
    }

    printf("\n[+] CER (%%), mean over %d seeds\n\n", nSeeds);
    printf("  WPM ");
    for (auto snr_db : snrs_db) printf(" | %+5g dB", snr_db);
    printf("\n");
    for (size_t iw = 0; iw < speeds_wpm.size(); ++iw) {
        printf("%5g ", speeds_wpm[iw]);
        for (size_t is = 0; is < snrs_db.size(); ++is) {
            printf(" | %8.1f", 100.0f*cer[iw][is]);
        }
        printf("\n");
    }
    printf(" mean ");
    for (size_t is = 0; is < snrs_db.size(); ++is) {
        float sum = 0.0f;
        for (size_t iw = 0; iw < speeds_wpm.size(); ++iw) sum += cer[iw][is];
        printf(" | %8.1f", 100.0f*sum/speeds_wpm.size());
    }
    printf("\n");

    return 0;
}
