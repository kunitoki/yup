
#include <cstdint>
#include <cmath>
#include <string>
#include <cstring>
#include <array>
#include <stdexcept>
#include <type_traits>
#include <limits>

//==============================================================================
/// Auto-generated C++ class for the 'CmajorTestPatch' processor
///

#if ! (defined (__cplusplus) && (__cplusplus >= 201703L))
 #error "This code requires that your compiler is set to use C++17 or later!"
#endif

struct CmajorTestPatch
{
    CmajorTestPatch() = default;
    ~CmajorTestPatch() = default;

    static constexpr std::string_view name = "CmajorTestPatch";

    //==============================================================================
    using EndpointHandle = uint32_t;

    enum class EndpointType
    {
        stream,
        event,
        value
    };

    struct EndpointInfo
    {
        uint32_t handle;
        const char* name;
        EndpointType endpointType;
    };

    //==============================================================================
    static constexpr uint32_t numInputEndpoints  = 12;
    static constexpr uint32_t numOutputEndpoints = 9;

    static constexpr uint32_t maxFramesPerBlock  = 64;
    static constexpr uint32_t eventBufferSize    = 32;
    static constexpr uint32_t maxOutputEventSize = 8;
    static constexpr double   latency            = 0.000000;

    enum class EndpointHandles
    {
        in              = 1 ,
        sidechain       = 2 ,
        out             = 13,
        frames          = 14,
        midiIn          = 3 ,
        midiOut         = 15,
        tempoIn         = 4 ,
        timeSignatureIn = 5 ,
        transportIn     = 6 ,
        positionIn      = 7 ,
        gain            = 8 ,
        offset          = 9 ,
        mute            = 10,
        mode            = 11,
        cutoff          = 12,
        tempo           = 16,
        numerator       = 17,
        quarterNote     = 18,
        playing         = 19,
        note            = 20,
        pair            = 21
    };

    static constexpr uint32_t getEndpointHandleForName (std::string_view endpointName)
    {
        if (endpointName == "in")               return static_cast<uint32_t> (EndpointHandles::in);
        if (endpointName == "sidechain")        return static_cast<uint32_t> (EndpointHandles::sidechain);
        if (endpointName == "out")              return static_cast<uint32_t> (EndpointHandles::out);
        if (endpointName == "frames")           return static_cast<uint32_t> (EndpointHandles::frames);
        if (endpointName == "midiIn")           return static_cast<uint32_t> (EndpointHandles::midiIn);
        if (endpointName == "midiOut")          return static_cast<uint32_t> (EndpointHandles::midiOut);
        if (endpointName == "tempoIn")          return static_cast<uint32_t> (EndpointHandles::tempoIn);
        if (endpointName == "timeSignatureIn")  return static_cast<uint32_t> (EndpointHandles::timeSignatureIn);
        if (endpointName == "transportIn")      return static_cast<uint32_t> (EndpointHandles::transportIn);
        if (endpointName == "positionIn")       return static_cast<uint32_t> (EndpointHandles::positionIn);
        if (endpointName == "gain")             return static_cast<uint32_t> (EndpointHandles::gain);
        if (endpointName == "offset")           return static_cast<uint32_t> (EndpointHandles::offset);
        if (endpointName == "mute")             return static_cast<uint32_t> (EndpointHandles::mute);
        if (endpointName == "mode")             return static_cast<uint32_t> (EndpointHandles::mode);
        if (endpointName == "cutoff")           return static_cast<uint32_t> (EndpointHandles::cutoff);
        if (endpointName == "tempo")            return static_cast<uint32_t> (EndpointHandles::tempo);
        if (endpointName == "numerator")        return static_cast<uint32_t> (EndpointHandles::numerator);
        if (endpointName == "quarterNote")      return static_cast<uint32_t> (EndpointHandles::quarterNote);
        if (endpointName == "playing")          return static_cast<uint32_t> (EndpointHandles::playing);
        if (endpointName == "note")             return static_cast<uint32_t> (EndpointHandles::note);
        if (endpointName == "pair")             return static_cast<uint32_t> (EndpointHandles::pair);
        return 0;
    }

    static constexpr EndpointInfo inputEndpoints[] =
    {
        { 1,   "in",               EndpointType::stream },
        { 2,   "sidechain",        EndpointType::stream },
        { 3,   "midiIn",           EndpointType::event  },
        { 4,   "tempoIn",          EndpointType::event  },
        { 5,   "timeSignatureIn",  EndpointType::event  },
        { 6,   "transportIn",      EndpointType::event  },
        { 7,   "positionIn",       EndpointType::event  },
        { 8,   "gain",             EndpointType::value  },
        { 9,   "offset",           EndpointType::event  },
        { 10,  "mute",             EndpointType::value  },
        { 11,  "mode",             EndpointType::value  },
        { 12,  "cutoff",           EndpointType::value  }
    };

    static constexpr EndpointInfo outputEndpoints[] =
    {
        { 13,  "out",          EndpointType::stream },
        { 14,  "frames",       EndpointType::stream },
        { 15,  "midiOut",      EndpointType::event  },
        { 16,  "tempo",        EndpointType::value  },
        { 17,  "numerator",    EndpointType::value  },
        { 18,  "quarterNote",  EndpointType::value  },
        { 19,  "playing",      EndpointType::event  },
        { 20,  "note",         EndpointType::event  },
        { 21,  "pair",         EndpointType::event  }
    };

    //==============================================================================
    static constexpr uint32_t numAudioInputChannels  = 3;
    static constexpr uint32_t numAudioOutputChannels = 3;

    static constexpr std::array outputAudioStreams
    {
        outputEndpoints[0],
        outputEndpoints[1]
    };

    static constexpr std::array outputEvents
    {
        outputEndpoints[2],
        outputEndpoints[6],
        outputEndpoints[7],
        outputEndpoints[8]
    };

    static constexpr std::array outputMIDIEvents
    {
        outputEndpoints[2]
    };

    static constexpr std::array inputAudioStreams
    {
        inputEndpoints[0],
        inputEndpoints[1]
    };

    static constexpr std::array inputEvents
    {
        inputEndpoints[2],
        inputEndpoints[3],
        inputEndpoints[4],
        inputEndpoints[5],
        inputEndpoints[6],
        inputEndpoints[8]
    };

    static constexpr std::array inputMIDIEvents
    {
        inputEndpoints[2]
    };

    static constexpr std::array inputParameters
    {
        inputEndpoints[7],
        inputEndpoints[8],
        inputEndpoints[9],
        inputEndpoints[10],
        inputEndpoints[11]
    };

    static constexpr const char* programDetailsJSON =
            "{\n"
            "  \"mainProcessor\": \"CmajorTestPatch\",\n"
            "  \"inputs\": [\n"
            "    {\n"
            "      \"endpointID\": \"in\",\n"
            "      \"endpointType\": \"stream\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"vector\",\n"
            "        \"element\": {\n"
            "          \"type\": \"float32\"\n"
            "        },\n"
            "        \"size\": 2\n"
            "      },\n"
            "      \"purpose\": \"audio in\",\n"
            "      \"numAudioChannels\": 2\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"sidechain\",\n"
            "      \"endpointType\": \"stream\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float32\"\n"
            "      },\n"
            "      \"purpose\": \"audio in\",\n"
            "      \"numAudioChannels\": 1\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"midiIn\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"object\",\n"
            "        \"class\": \"Message\",\n"
            "        \"members\": {\n"
            "          \"message\": {\n"
            "            \"type\": \"int32\"\n"
            "          }\n"
            "        }\n"
            "      },\n"
            "      \"purpose\": \"midi in\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"tempoIn\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"object\",\n"
            "        \"class\": \"Tempo\",\n"
            "        \"members\": {\n"
            "          \"bpm\": {\n"
            "            \"type\": \"float32\"\n"
            "          }\n"
            "        }\n"
            "      },\n"
            "      \"purpose\": \"tempo\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"timeSignatureIn\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"object\",\n"
            "        \"class\": \"TimeSignature\",\n"
            "        \"members\": {\n"
            "          \"numerator\": {\n"
            "            \"type\": \"int32\"\n"
            "          },\n"
            "          \"denominator\": {\n"
            "            \"type\": \"int32\"\n"
            "          }\n"
            "        }\n"
            "      },\n"
            "      \"purpose\": \"time signature\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"transportIn\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"object\",\n"
            "        \"class\": \"TransportState\",\n"
            "        \"members\": {\n"
            "          \"flags\": {\n"
            "            \"type\": \"int32\"\n"
            "          }\n"
            "        }\n"
            "      },\n"
            "      \"purpose\": \"transport state\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"positionIn\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"object\",\n"
            "        \"class\": \"Position\",\n"
            "        \"members\": {\n"
            "          \"frameIndex\": {\n"
            "            \"type\": \"int64\"\n"
            "          },\n"
            "          \"quarterNote\": {\n"
            "            \"type\": \"float64\"\n"
            "          },\n"
            "          \"barStartQuarterNote\": {\n"
            "            \"type\": \"float64\"\n"
            "          }\n"
            "        }\n"
            "      },\n"
            "      \"purpose\": \"timeline position\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"gain\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"name\": \"Gain\",\n"
            "        \"min\": 0.0,\n"
            "        \"max\": 2,\n"
            "        \"init\": 1,\n"
            "        \"unit\": \"x\",\n"
            "        \"group\": \"Main\"\n"
            "      },\n"
            "      \"purpose\": \"parameter\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"offset\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"name\": \"Offset\",\n"
            "        \"min\": -1,\n"
            "        \"max\": 1,\n"
            "        \"init\": 0.0,\n"
            "        \"text\": \"%+2f\"\n"
            "      },\n"
            "      \"purpose\": \"parameter\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"mute\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"bool\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"name\": \"Mute\",\n"
            "        \"boolean\": true\n"
            "      },\n"
            "      \"purpose\": \"parameter\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"mode\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"int32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"name\": \"Mode\",\n"
            "        \"text\": \"Thru|Half|Double\",\n"
            "        \"automatable\": false\n"
            "      },\n"
            "      \"purpose\": \"parameter\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"cutoff\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"name\": \"Cutoff\",\n"
            "        \"min\": 20,\n"
            "        \"max\": 20000,\n"
            "        \"mid\": 1000,\n"
            "        \"init\": 440,\n"
            "        \"unit\": \"Hz\"\n"
            "      },\n"
            "      \"purpose\": \"parameter\"\n"
            "    }\n"
            "  ],\n"
            "  \"outputs\": [\n"
            "    {\n"
            "      \"endpointID\": \"out\",\n"
            "      \"endpointType\": \"stream\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"vector\",\n"
            "        \"element\": {\n"
            "          \"type\": \"float32\"\n"
            "        },\n"
            "        \"size\": 2\n"
            "      },\n"
            "      \"purpose\": \"audio out\",\n"
            "      \"numAudioChannels\": 2\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"frames\",\n"
            "      \"endpointType\": \"stream\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float64\"\n"
            "      },\n"
            "      \"purpose\": \"audio out\",\n"
            "      \"numAudioChannels\": 1\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"midiOut\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"object\",\n"
            "        \"class\": \"Message\",\n"
            "        \"members\": {\n"
            "          \"message\": {\n"
            "            \"type\": \"int32\"\n"
            "          }\n"
            "        }\n"
            "      },\n"
            "      \"purpose\": \"midi out\"\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"tempo\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"name\": \"Tempo\",\n"
            "        \"min\": 0,\n"
            "        \"max\": 300\n"
            "      }\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"numerator\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"int32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"min\": 0,\n"
            "        \"max\": 32\n"
            "      }\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"quarterNote\",\n"
            "      \"endpointType\": \"value\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"float64\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"min\": 0,\n"
            "        \"max\": 100000\n"
            "      }\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"playing\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"bool\"\n"
            "      }\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"note\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataType\": {\n"
            "        \"type\": \"int32\"\n"
            "      },\n"
            "      \"annotation\": {\n"
            "        \"min\": 0,\n"
            "        \"max\": 127\n"
            "      }\n"
            "    },\n"
            "    {\n"
            "      \"endpointID\": \"pair\",\n"
            "      \"endpointType\": \"event\",\n"
            "      \"dataTypes\": [\n"
            "        {\n"
            "          \"type\": \"float32\"\n"
            "        },\n"
            "        {\n"
            "          \"type\": \"int32\"\n"
            "        }\n"
            "      ]\n"
            "    }\n"
            "  ]\n"
            "}";

    //==============================================================================
    #if __clang__
     #pragma clang diagnostic push
     #pragma clang diagnostic ignored "-Wunused-variable"
     #pragma clang diagnostic ignored "-Wunused-parameter"
     #pragma clang diagnostic ignored "-Wunused-label"
     #pragma clang diagnostic ignored "-Wtautological-compare"
     #pragma clang diagnostic ignored "-Wunknown-warning-option"

     #if __clang_major__ >= 14
      #pragma clang diagnostic ignored "-Wunused-but-set-variable"
     #endif

     #if __clang_major__ >= 17
      #pragma clang diagnostic ignored "-Wnan-infinity-disabled"
     #endif

    #elif __GNUC__
     #pragma GCC diagnostic push
     #pragma GCC diagnostic ignored "-Wunused-variable"
     #pragma GCC diagnostic ignored "-Wunused-parameter"
     #pragma GCC diagnostic ignored "-Wunused-but-set-variable"
     #pragma GCC diagnostic ignored "-Wunused-label"
    #else
     #pragma warning (push, 0)
     #pragma warning (disable: 4702)
     #pragma warning (disable: 4706)
    #endif

    //==============================================================================
    struct intrinsics
    {
        template <typename T> static constexpr bool isIntType()     { return std::is_integral<T>::value && ! std::is_same<T, bool>::value; }
        template <typename T> using UnsignedVersion = typename std::make_unsigned<T>::type;

        template <typename T> static constexpr T add (T a, T b)
        {
            if constexpr (isIntType<T>())
                return static_cast<T> (static_cast<UnsignedVersion<T>> (a) + static_cast<UnsignedVersion<T>> (b));
            else
                return a + b;
        }

        template <typename T> static constexpr T subtract (T a, T b)
        {
            if constexpr (isIntType<T>())
                return static_cast<T> (static_cast<UnsignedVersion<T>> (a) - static_cast<UnsignedVersion<T>> (b));
            else
                return a - b;
        }

        template <typename T> static constexpr T multiply (T a, T b)
        {
            if constexpr (isIntType<T>())
                return static_cast<T> (static_cast<UnsignedVersion<T>> (a) * static_cast<UnsignedVersion<T>> (b));
            else
                return a * b;
        }

        template <typename T> static constexpr T leftShift (T a, T b)
        {
            if constexpr (isIntType<T>())
                return static_cast<T> (static_cast<UnsignedVersion<T>> (a) << b);
            else
                return a << b;
        }

        template <typename T> static constexpr void addTo (T& a, int32_t b)
        {
            a = add (a, static_cast<T> (b));
        }

        template <typename T> static constexpr T negate (T a)
        {
            if constexpr (isIntType<T>())
                return static_cast<T> (static_cast<UnsignedVersion<T>> (0) - static_cast<UnsignedVersion<T>> (a));
            else
                return -a;
        }

        template <typename T> static T modulo (T a, T b)
        {
            if constexpr (std::is_floating_point<T>::value)
                return std::fmod (a, b);
            else
                return a % b;
        }

        template <typename T> static T addModulo2Pi (T a, T b)
        {
            constexpr auto twoPi = static_cast<T> (3.141592653589793238 * 2);
            auto n = a + b;
            return n >= twoPi ? std::remainder (n, twoPi) : n;
        }

        template <typename T> static T abs           (T a)              { return std::abs (a); }
        template <typename T> static T min           (T a, T b)         { return std::min (a, b); }
        template <typename T> static T max           (T a, T b)         { return std::max (a, b); }
        template <typename T> static T clamp         (T a, T b, T c)    { return a < b ? b : (a > c ? c : a); }
        template <typename T> static T wrap          (T a, T b)         { if (b == 0) return 0; auto n = modulo (a, b); if (n < 0) n += b; return n; }
        template <typename T> static T fmod          (T a, T b)         { return std::fmod (a, b); }
        template <typename T> static T remainder     (T a, T b)         { return std::remainder (a, b); }
        template <typename T> static T floor         (T a)              { return std::floor (a); }
        template <typename T> static T ceil          (T a)              { return std::ceil (a); }
        template <typename T> static T rint          (T a)              { return std::rint (a); }
        template <typename T> static T sqrt          (T a)              { return std::sqrt (a); }
        template <typename T> static T pow           (T a, T b)         { return std::pow (a, b); }
        template <typename T> static T exp           (T a)              { return std::exp (a); }
        template <typename T> static T log           (T a)              { return std::log (a); }
        template <typename T> static T log10         (T a)              { return std::log10 (a); }
        template <typename T> static T sin           (T a)              { return std::sin (a); }
        template <typename T> static T cos           (T a)              { return std::cos (a); }
        template <typename T> static T tan           (T a)              { return std::tan (a); }
        template <typename T> static T sinh          (T a)              { return std::sinh (a); }
        template <typename T> static T cosh          (T a)              { return std::cosh (a); }
        template <typename T> static T tanh          (T a)              { return std::tanh (a); }
        template <typename T> static T asinh         (T a)              { return std::asinh (a); }
        template <typename T> static T acosh         (T a)              { return std::acosh (a); }
        template <typename T> static T atanh         (T a)              { return std::atanh (a); }
        template <typename T> static T asin          (T a)              { return std::asin (a); }
        template <typename T> static T acos          (T a)              { return std::acos (a); }
        template <typename T> static T atan          (T a)              { return std::atan (a); }
        template <typename T> static T atan2         (T a, T b)         { return std::atan2 (a, b); }
        template <typename T> static T isnan         (T a)              { return std::isnan (a) ? 1 : 0; }
        template <typename T> static T isinf         (T a)              { return std::isinf (a) ? 1 : 0; }
        template <typename T> static T select        (bool c, T a, T b) { return c ? a : b; }

        static int32_t reinterpretFloatToInt (float   a)                { int32_t i; memcpy (std::addressof(i), std::addressof(a), sizeof(i)); return i; }
        static int64_t reinterpretFloatToInt (double  a)                { int64_t i; memcpy (std::addressof(i), std::addressof(a), sizeof(i)); return i; }
        static float   reinterpretIntToFloat (int32_t a)                { float   f; memcpy (std::addressof(f), std::addressof(a), sizeof(f)); return f; }
        static double  reinterpretIntToFloat (int64_t a)                { double  f; memcpy (std::addressof(f), std::addressof(a), sizeof(f)); return f; }

        static int32_t rightShiftUnsigned (int32_t a, int32_t b)        { return static_cast<int32_t> (static_cast<uint32_t> (a) >> b); }
        static int64_t rightShiftUnsigned (int64_t a, int64_t b)        { return static_cast<int64_t> (static_cast<uint64_t> (a) >> b); }

        struct VectorOps
        {
            template <typename Vec> static Vec abs     (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::abs (x); }); }
            template <typename Vec> static Vec min     (Vec a, Vec b)     { return a.performBinaryOp (b, [] (auto x, auto y) { return intrinsics::min (x, y); }); }
            template <typename Vec> static Vec max     (Vec a, Vec b)     { return a.performBinaryOp (b, [] (auto x, auto y) { return intrinsics::max (x, y); }); }
            template <typename Vec> static Vec sqrt    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::sqrt (x); }); }
            template <typename Vec> static Vec log     (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::log (x); }); }
            template <typename Vec> static Vec log10   (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::log10 (x); }); }
            template <typename Vec> static Vec sin     (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::sin (x); }); }
            template <typename Vec> static Vec cos     (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::cos (x); }); }
            template <typename Vec> static Vec tan     (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::tan (x); }); }
            template <typename Vec> static Vec sinh    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::sinh (x); }); }
            template <typename Vec> static Vec cosh    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::cosh (x); }); }
            template <typename Vec> static Vec tanh    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::tanh (x); }); }
            template <typename Vec> static Vec asinh   (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::asinh (x); }); }
            template <typename Vec> static Vec acosh   (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::acosh (x); }); }
            template <typename Vec> static Vec atanh   (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::atanh (x); }); }
            template <typename Vec> static Vec asin    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::asin (x); }); }
            template <typename Vec> static Vec acos    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::acos (x); }); }
            template <typename Vec> static Vec atan    (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::atan (x); }); }
            template <typename Vec> static Vec atan2   (Vec a, Vec b)     { return a.performBinaryOp (b, [] (auto x, auto y) { return intrinsics::atan2 (x, y); }); }
            template <typename Vec> static Vec pow     (Vec a, Vec b)     { return a.performBinaryOp (b, [] (auto x, auto y) { return intrinsics::pow (x, y); }); }
            template <typename Vec> static Vec exp     (Vec a)            { return a.performUnaryOp ([] (auto x) { return intrinsics::exp (x); }); }

            template <typename Vec> static Vec rightShiftUnsigned (Vec a, Vec b) { return a.performBinaryOp (b, [] (auto x, auto y) { return intrinsics::rightShiftUnsigned (x, y); }); }
        };
    };

    //==============================================================================
    static constexpr float  _inf32  =  std::numeric_limits<float>::infinity();
    static constexpr double _inf64  =  std::numeric_limits<double>::infinity();
    static constexpr float  _ninf32 = -std::numeric_limits<float>::infinity();
    static constexpr double _ninf64 = -std::numeric_limits<double>::infinity();
    static constexpr float  _nan32  =  std::numeric_limits<float>::quiet_NaN();
    static constexpr double _nan64  =  std::numeric_limits<double>::quiet_NaN();

    using SizeType = int32_t;
    using IndexType = int32_t;
    using StringHandle = uint32_t;

    struct Null
    {
        template <typename AnyType> operator AnyType() const    { return {}; }
        Null operator[] (IndexType) const                       { return {}; }
    };

    //==============================================================================
    template <typename ElementType, SizeType numElements>
    struct Array
    {
        Array() = default;
        Array (Null) {}
        Array (const Array&) = default;

        template <typename ElementOrList>
        Array (const ElementOrList& value) noexcept
        {
            if constexpr (std::is_convertible<ElementOrList, ElementType>::value)
            {
                for (IndexType i = 0; i < numElements; ++i)
                    this->elements[i] = static_cast<ElementType> (value);
            }
            else
            {
                for (IndexType i = 0; i < numElements; ++i)
                    this->elements[i] = static_cast<ElementType> (value[i]);
            }
        }

        template <typename... Others>
        Array (ElementType e0, ElementType e1, Others... others) noexcept
        {
            this->elements[0] = static_cast<ElementType> (e0);
            this->elements[1] = static_cast<ElementType> (e1);

            if constexpr (numElements > 2)
            {
                const ElementType initialisers[] = { static_cast<ElementType> (others)... };

                for (size_t i = 0; i < sizeof...(others); ++i)
                    this->elements[i + 2] = initialisers[i];
            }
        }

        Array (const ElementType* rawArray, size_t) noexcept
        {
            for (IndexType i = 0; i < numElements; ++i)
                this->elements[i] = rawArray[i];
        }

        Array& operator= (const Array&) noexcept = default;
        Array& operator= (Null) noexcept                 { this->clear(); return *this; }

        template <typename ElementOrList>
        Array& operator= (const ElementOrList& value) noexcept
        {
            if constexpr (std::is_convertible<ElementOrList, ElementType>::value)
            {
                for (IndexType i = 0; i < numElements; ++i)
                    this->elements[i] = static_cast<ElementType> (value);
            }
            else
            {
                for (IndexType i = 0; i < numElements; ++i)
                    this->elements[i] = static_cast<ElementType> (value[i]);
            }
        }

        static constexpr SizeType size()                                    { return numElements; }

        const ElementType& operator[] (IndexType index) const noexcept      { return this->elements[index]; }
        ElementType& operator[] (IndexType index) noexcept                  { return this->elements[index]; }

        void clear() noexcept
        {
            for (auto& element : elements)
                element = ElementType();
        }

        void clear (SizeType numElementsToClear) noexcept
        {
            for (SizeType i = 0; i < numElementsToClear; ++i)
                elements[i] = ElementType();
        }

        ElementType elements[numElements] = {};
    };

    //==============================================================================
    template <typename ElementType, SizeType numElements>
    struct Vector  : public Array<ElementType, numElements>
    {
        Vector() = default;
        Vector (Null) {}

        template <typename ElementOrList>
        Vector (const ElementOrList& value) noexcept  : Array<ElementType, numElements> (value) {}

        template <typename... Others>
        Vector (ElementType e0, ElementType e1, Others... others) noexcept  : Array<ElementType, numElements> (e0, e1, others...) {}

        Vector (const ElementType* rawArray, size_t) noexcept  : Array<ElementType, numElements> (rawArray, size_t()) {}

        template <typename ElementOrList>
        Vector& operator= (const ElementOrList& value) noexcept { return Array<ElementType, numElements>::operator= (value); }

        Vector& operator= (Null) noexcept { this->clear(); return *this; }

        operator ElementType() const noexcept
        {
            static_assert (numElements == 1);
            return this->elements[0];
        }

        constexpr auto operator!() const noexcept     { return performUnaryOp ([] (ElementType n) { return ! n; }); }
        constexpr auto operator~() const noexcept     { return performUnaryOp ([] (ElementType n) { return ~n; }); }
        constexpr auto operator-() const noexcept     { return performUnaryOp ([] (ElementType n) { return intrinsics::negate (n); }); }

        constexpr auto operator+ (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return intrinsics::add (a, b); }); }
        constexpr auto operator- (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return intrinsics::subtract (a, b); }); }
        constexpr auto operator* (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return intrinsics::multiply (a, b); }); }
        constexpr auto operator/ (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return a / b; }); }
        constexpr auto operator% (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return intrinsics::modulo (a, b); }); }
        constexpr auto operator& (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return a & b; }); }
        constexpr auto operator| (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return a | b; }); }
        constexpr auto operator<< (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return intrinsics::leftShift (a, b); }); }
        constexpr auto operator>> (const Vector& rhs) const noexcept   { return performBinaryOp (rhs, [] (ElementType a, ElementType b) { return a >> b; }); }

        constexpr auto operator== (const Vector& rhs) const noexcept  { return performComparison (rhs, [] (ElementType a, ElementType b) { return a == b; }); }
        constexpr auto operator!= (const Vector& rhs) const noexcept  { return performComparison (rhs, [] (ElementType a, ElementType b) { return a != b; }); }
        constexpr auto operator<  (const Vector& rhs) const noexcept  { return performComparison (rhs, [] (ElementType a, ElementType b) { return a < b; }); }
        constexpr auto operator<= (const Vector& rhs) const noexcept  { return performComparison (rhs, [] (ElementType a, ElementType b) { return a <= b; }); }
        constexpr auto operator>  (const Vector& rhs) const noexcept  { return performComparison (rhs, [] (ElementType a, ElementType b) { return a > b; }); }
        constexpr auto operator>= (const Vector& rhs) const noexcept  { return performComparison (rhs, [] (ElementType a, ElementType b) { return a >= b; }); }

        template <typename Functor>
        constexpr Vector performUnaryOp (Functor&& f) const noexcept
        {
            Vector result;

            for (IndexType i = 0; i < numElements; ++i)
                result.elements[i] = f (this->elements[i]);

            return result;
        }

        template <typename Functor>
        constexpr Vector performBinaryOp (const Vector& rhs, Functor&& f) const noexcept
        {
            Vector result;

            for (IndexType i = 0; i < numElements; ++i)
                result.elements[i] = f (this->elements[i], rhs.elements[i]);

            return result;
        }

        template <typename Functor>
        constexpr Vector<bool, numElements> performComparison (const Vector& rhs, Functor&& f) const noexcept
        {
            Vector<bool, numElements> result;

            for (IndexType i = 0; i < numElements; ++i)
                result.elements[i] = f (this->elements[i], rhs.elements[i]);

            return result;
        }
    };

    //==============================================================================
    template <typename ElementType>
    struct Slice
    {
        Slice() = default;
        Slice (Null) {}
        Slice (ElementType* e, SizeType size) : elements (e), numElements (size) {}
        Slice (const Slice&) = default;
        Slice& operator= (const Slice&) = default;
        template <typename ArrayType> Slice (const ArrayType& a) : elements (const_cast<ArrayType&> (a).elements), numElements (a.size()) {}
        template <typename ArrayType> Slice (const ArrayType& a, SizeType offset, SizeType size) : elements (const_cast<ArrayType&> (a).elements + offset), numElements (size) {}

        constexpr SizeType size() const                                     { return numElements; }
        ElementType operator[] (IndexType index) const noexcept             { return numElements == 0 ? ElementType() : elements[index]; }
        ElementType& operator[] (IndexType index) noexcept                  { return numElements == 0 ? emptyValue : elements[index]; }

        Slice slice (IndexType start, IndexType end) noexcept
        {
            if (numElements == 0) return {};
            if (start >= numElements) return {};

            return { elements + start, std::min (static_cast<SizeType> (end - start), numElements - start) };
        }

        const Slice slice (IndexType start, IndexType end) const noexcept
        {
            if (numElements == 0) return {};
            if (start >= numElements) return {};

            return { elements + start, std::min (static_cast<SizeType> (end - start), numElements - start) };
        }

        ElementType* elements = nullptr;
        SizeType numElements = 0;

        static inline ElementType emptyValue {};
    };

    //==============================================================================
    struct _CmajorTestPatch_State
    {
        float offsetValue = {};
        int64_t frame = {};
        int32_t _sessionID = {};
        double _frequency = {};
        float _v_gain = {};
        bool _v_mute = {};
        int32_t _v_mode = {};
        float _v_cutoff = {};
        float _v_tempo = {};
        int32_t _v_numerator = {};
        double _v_quarterNote = {};
        int32_t _resumeIndex = {};
    };

    struct CmajorTestPatch_value_gain
    {
        float value = {};
        float increment = {};
        int32_t frames = {};
    };

    struct CmajorTestPatch_value_cutoff
    {
        float value = {};
        float increment = {};
        int32_t frames = {};
    };

    struct std_midi_Message
    {
        int32_t message = {};
    };

    struct CmajorTestPatch_eventValue_midiOut
    {
        int32_t frame = {};
        int32_t type = {};
        std_midi_Message value_0;
    };

    struct CmajorTestPatch_eventValue_playing
    {
        int32_t frame = {};
        int32_t type = {};
        bool value_0 = {};
    };

    struct CmajorTestPatch_eventValue_note
    {
        int32_t frame = {};
        int32_t type = {};
        int32_t value_0 = {};
    };

    struct CmajorTestPatch_eventValue_pair
    {
        int32_t frame = {};
        int32_t type = {};
        float value_0 = {};
        int32_t value_1 = {};
    };

    struct CmajorTestPatch_State
    {
        int32_t _activeRamps = {};
        int32_t _currentFrame = {};
        _CmajorTestPatch_State _state;
        CmajorTestPatch_value_gain _v_gain;
        bool _v_mute = {};
        int32_t _v_mode = {};
        CmajorTestPatch_value_cutoff _v_cutoff;
        int32_t midiOut_eventCount = {};
        Array<CmajorTestPatch_eventValue_midiOut, 32> midiOut;
        float _v_tempo = {};
        int32_t _v_numerator = {};
        double _v_quarterNote = {};
        int32_t playing_eventCount = {};
        Array<CmajorTestPatch_eventValue_playing, 32> playing;
        int32_t note_eventCount = {};
        Array<CmajorTestPatch_eventValue_note, 32> note;
        int32_t pair_eventCount = {};
        Array<CmajorTestPatch_eventValue_pair, 32> pair;
    };

    struct std_timeline_Tempo
    {
        float bpm = {};
    };

    struct std_timeline_TimeSignature
    {
        int32_t numerator = {};
        int32_t denominator = {};
    };

    struct std_timeline_TransportState
    {
        int32_t flags = {};
    };

    struct std_timeline_Position
    {
        int64_t frameIndex = {};
        double quarterNote = {};
        double barStartQuarterNote = {};
    };

    struct CmajorTestPatch_IO
    {
        Array<Vector<float, 2>, 64> in;
        Array<float, 64> sidechain;
        Array<Vector<float, 2>, 64> out;
        Array<double, 64> frames;
    };

    struct _CmajorTestPatch_IO
    {
        Vector<float, 2> in;
        float sidechain = {};
        Vector<float, 2> out;
        double frames = {};
    };

    //==============================================================================
    double getMaxFrequency() const
    {
        return 192000.0;
    }

    void initialise (int32_t sessionID, double frequency)
    {
        if (frequency > getMaxFrequency()) throw std::runtime_error ("frequency out of range");
        initSessionID = sessionID;
        initFrequency = frequency;
        reset();
    }

    void reset()
    {
        std::memset (reinterpret_cast<char*> (&cmajState), 0, sizeof (cmajState));
        int32_t processorID = 0;
        _initialise (cmajState, processorID, initSessionID, initFrequency);
    }

    void advance (int32_t frames)
    {
        cmajIO.out.clear (static_cast<SizeType> (frames));
        cmajIO.frames.clear (static_cast<SizeType> (frames));
        _advance (cmajState, cmajIO, frames);
    }

    void copyOutputValue (EndpointHandle endpointHandle, void* dest)
    {
        if (endpointHandle == 16) { std::memcpy (reinterpret_cast<char*> (dest), std::addressof (cmajState._v_tempo), 4); return; }
        if (endpointHandle == 17) { std::memcpy (reinterpret_cast<char*> (dest), std::addressof (cmajState._v_numerator), 4); return; }
        if (endpointHandle == 18) { std::memcpy (reinterpret_cast<char*> (dest), std::addressof (cmajState._v_quarterNote), 8); return; }
        throw std::runtime_error ("Unknown value endpointHandle:" + std::to_string (endpointHandle));
    }

    void copyOutputFrames (EndpointHandle endpointHandle, void* dest, uint32_t numFramesToCopy)
    {
        if (endpointHandle == 13) { std::memcpy (reinterpret_cast<char*> (dest), std::addressof (cmajIO.out), 8 * numFramesToCopy); std::memset (reinterpret_cast<char*> (std::addressof (cmajIO.out)), 0, 8 * numFramesToCopy); return; }
        if (endpointHandle == 14) { std::memcpy (reinterpret_cast<char*> (dest), std::addressof (cmajIO.frames), 8 * numFramesToCopy); std::memset (reinterpret_cast<char*> (std::addressof (cmajIO.frames)), 0, 8 * numFramesToCopy); return; }
        throw std::runtime_error ("Unknown stream endpointHandle:" + std::to_string (endpointHandle));
    }

    uint32_t getNumOutputEvents (EndpointHandle endpointHandle)
    {
        if (endpointHandle == 15) return (uint32_t) cmajState.midiOut_eventCount;
        if (endpointHandle == 19) return (uint32_t) cmajState.playing_eventCount;
        if (endpointHandle == 20) return (uint32_t) cmajState.note_eventCount;
        if (endpointHandle == 21) return (uint32_t) cmajState.pair_eventCount;
        throw std::runtime_error ("Unknown event endpointHandle:" + std::to_string (endpointHandle));
        return {};
    }

    void resetOutputEventCount (EndpointHandle endpointHandle)
    {
        if (endpointHandle == 15) { cmajState.midiOut_eventCount = 0; return; }
        if (endpointHandle == 19) { cmajState.playing_eventCount = 0; return; }
        if (endpointHandle == 20) { cmajState.note_eventCount = 0; return; }
        if (endpointHandle == 21) { cmajState.pair_eventCount = 0; return; }
    }

    uint32_t getOutputEventType (EndpointHandle endpointHandle, uint32_t index)
    {
        if (endpointHandle == 15) return (uint32_t) cmajState.midiOut[(IndexType) index].type;
        if (endpointHandle == 19) return (uint32_t) cmajState.playing[(IndexType) index].type;
        if (endpointHandle == 20) return (uint32_t) cmajState.note[(IndexType) index].type;
        if (endpointHandle == 21) return (uint32_t) cmajState.pair[(IndexType) index].type;
        throw std::runtime_error ("Unknown event endpointHandle:" + std::to_string (endpointHandle));
        return {};
    }

    static uint32_t getOutputEventDataSize (EndpointHandle endpointHandle, uint32_t typeIndex)
    {
        (void) endpointHandle; (void) typeIndex;

        if (endpointHandle == 15 && typeIndex == 0) return 4;
        if (endpointHandle == 19 && typeIndex == 0) return 4;
        if (endpointHandle == 20 && typeIndex == 0) return 4;
        if (endpointHandle == 21 && typeIndex == 0) return 4;
        if (endpointHandle == 21 && typeIndex == 1) return 4;
        throw std::runtime_error ("Unknown event endpointHandle:" + std::to_string (endpointHandle));
        return 0;
    }

    uint32_t readOutputEvent (EndpointHandle endpointHandle, uint32_t index, unsigned char* dest)
    {
        if (endpointHandle == 15)
        {
            auto& event = cmajState.midiOut[(IndexType) index];
            if (event.type == 0)
            {
                memcpy (dest, std::addressof (event.value_0.message), 4);
                dest += 4;
                return (uint32_t) event.frame;
            }
        }
        if (endpointHandle == 19)
        {
            auto& event = cmajState.playing[(IndexType) index];
            if (event.type == 0)
            {
                { int32_t t = event.value_0; memcpy (dest, std::addressof (t), 4);
                dest += 4;
                }
                return (uint32_t) event.frame;
            }
        }
        if (endpointHandle == 20)
        {
            auto& event = cmajState.note[(IndexType) index];
            if (event.type == 0)
            {
                memcpy (dest, std::addressof (event.value_0), 4);
                dest += 4;
                return (uint32_t) event.frame;
            }
        }
        if (endpointHandle == 21)
        {
            auto& event = cmajState.pair[(IndexType) index];
            if (event.type == 0)
            {
                memcpy (dest, std::addressof (event.value_0), 4);
                dest += 4;
                return (uint32_t) event.frame;
            }
            if (event.type == 1)
            {
                memcpy (dest, std::addressof (event.value_1), 4);
                dest += 4;
                return (uint32_t) event.frame;
            }
        }

        throw std::runtime_error ("Unknown event endpointHandle:" + std::to_string (endpointHandle));
        return {};
    }

    void addEvent_midiIn (const std_midi_Message& event)
    {
        _sendEvent_midiIn (cmajState, event);
    }

    void addEvent_tempoIn (const std_timeline_Tempo& event)
    {
        _sendEvent_tempoIn (cmajState, event);
    }

    void addEvent_timeSignatureIn (const std_timeline_TimeSignature& event)
    {
        _sendEvent_timeSignatureIn (cmajState, event);
    }

    void addEvent_transportIn (const std_timeline_TransportState& event)
    {
        _sendEvent_transportIn (cmajState, event);
    }

    void addEvent_positionIn (const std_timeline_Position& event)
    {
        _sendEvent_positionIn (cmajState, event);
    }

    void addEvent_offset (float event)
    {
        _sendEvent_offset (cmajState, event);
    }

    void addEvent (EndpointHandle endpointHandle, uint32_t typeIndex, const unsigned char* eventData)
    {
        (void) endpointHandle; (void) typeIndex; (void) eventData;

        if (endpointHandle == 3)
        {
            std_midi_Message value;
            memcpy (&value.message, eventData, 4);
            eventData += 4;
            return addEvent_midiIn (value);
        }

        if (endpointHandle == 4)
        {
            std_timeline_Tempo value;
            memcpy (&value.bpm, eventData, 4);
            eventData += 4;
            return addEvent_tempoIn (value);
        }

        if (endpointHandle == 5)
        {
            std_timeline_TimeSignature value;
            memcpy (&value.numerator, eventData, 4);
            eventData += 4;
            memcpy (&value.denominator, eventData, 4);
            eventData += 4;
            return addEvent_timeSignatureIn (value);
        }

        if (endpointHandle == 6)
        {
            std_timeline_TransportState value;
            memcpy (&value.flags, eventData, 4);
            eventData += 4;
            return addEvent_transportIn (value);
        }

        if (endpointHandle == 7)
        {
            std_timeline_Position value;
            memcpy (&value.frameIndex, eventData, 8);
            eventData += 8;
            memcpy (&value.quarterNote, eventData, 8);
            eventData += 8;
            memcpy (&value.barStartQuarterNote, eventData, 8);
            eventData += 8;
            return addEvent_positionIn (value);
        }

        if (endpointHandle == 9)
        {
            float value;
            memcpy (&value, eventData, 4);
            eventData += 4;
            return addEvent_offset (value);
        }
    }

    void setValue (EndpointHandle endpointHandle, const void* value, int32_t frames)
    {
        if (endpointHandle == 8) return _setValue_gain (cmajState, *(float*) value, frames);
        if (endpointHandle == 10) return _setValue_mute (cmajState, *(bool*) value, frames);
        if (endpointHandle == 11) return _setValue_mode (cmajState, *(int32_t*) value, frames);
        if (endpointHandle == 12) return _setValue_cutoff (cmajState, *(float*) value, frames);
    }

    void setInputFrames_in (const void* data, uint32_t numFrames, uint32_t numTrailingFramesToClear)
    {
        memcpy (cmajIO.in.elements, data, numFrames * 8);
        if (numTrailingFramesToClear != 0) memset (reinterpret_cast<char*> (cmajIO.in.elements + numFrames), 0, numTrailingFramesToClear * 8);
    }

    void setInputFrames_sidechain (const void* data, uint32_t numFrames, uint32_t numTrailingFramesToClear)
    {
        memcpy (cmajIO.sidechain.elements, data, numFrames * 4);
        if (numTrailingFramesToClear != 0) memset (reinterpret_cast<char*> (cmajIO.sidechain.elements + numFrames), 0, numTrailingFramesToClear * 4);
    }

    void setInputFrames (EndpointHandle endpointHandle, const void* frameData, uint32_t numFrames, uint32_t numTrailingFramesToClear)
    {
        if (endpointHandle == 1) return setInputFrames_in (frameData, numFrames, numTrailingFramesToClear);
        if (endpointHandle == 2) return setInputFrames_sidechain (frameData, numFrames, numTrailingFramesToClear);
    }

    //==============================================================================
    // Rendering state values
    int32_t initSessionID;
    double initFrequency;
    CmajorTestPatch_State cmajState = {};
    CmajorTestPatch_IO cmajIO = {};

    //==============================================================================
    void _sendEvent_midiIn (CmajorTestPatch_State& _state, std_midi_Message value) noexcept
    {
        _CmajorTestPatch__midiIn (_state._state, value);
    }

    void _CmajorTestPatch__midiIn (_CmajorTestPatch_State& _state, std_midi_Message message) noexcept
    {
        _CmajorTestPatch___writeEvent_midiOut (_state, message);
        _CmajorTestPatch___writeEvent_note (_state, (message.message >> int32_t {8}) & int32_t {127});
        _CmajorTestPatch___writeEvent_pair (_state, static_cast<float> (message.message & int32_t {127}) / 127.0f);
        _CmajorTestPatch___writeEvent_pair_0 (_state, message.message >> int32_t {16});
    }

    void _CmajorTestPatch___writeEvent_midiOut (_CmajorTestPatch_State& _state, const std_midi_Message& value) noexcept
    {
        CmajorTestPatch___writeEvent_midiOut (state_upcast_struct_CmajorTestPatch_St_DNjhj(_state), value);
    }

    void CmajorTestPatch___writeEvent_midiOut (CmajorTestPatch_State& _state, const std_midi_Message& value) noexcept
    {
        CmajorTestPatch___writeEvent_midiOut_0 (_state, value);
    }

    void CmajorTestPatch___writeEvent_midiOut_0 (CmajorTestPatch_State& _state, const std_midi_Message& value) noexcept
    {
        if (_state.midiOut_eventCount < int32_t {32})
        {
            _state.midiOut[_state.midiOut_eventCount].frame = _state._currentFrame;
            _state.midiOut[_state.midiOut_eventCount].type = int32_t {0};
            _state.midiOut[_state.midiOut_eventCount].value_0 = value;
        }
        intrinsics::addTo (_state.midiOut_eventCount, 1);
    }

    void _CmajorTestPatch___writeEvent_note (_CmajorTestPatch_State& _state, int32_t value) noexcept
    {
        CmajorTestPatch___writeEvent_note (state_upcast_struct_CmajorTestPatch_St_DNjhj(_state), value);
    }

    void CmajorTestPatch___writeEvent_note (CmajorTestPatch_State& _state, const int32_t& value) noexcept
    {
        CmajorTestPatch___writeEvent_note_0 (_state, value);
    }

    void CmajorTestPatch___writeEvent_note_0 (CmajorTestPatch_State& _state, int32_t value) noexcept
    {
        if (_state.note_eventCount < int32_t {32})
        {
            _state.note[_state.note_eventCount].frame = _state._currentFrame;
            _state.note[_state.note_eventCount].type = int32_t {0};
            _state.note[_state.note_eventCount].value_0 = value;
        }
        intrinsics::addTo (_state.note_eventCount, 1);
    }

    void _CmajorTestPatch___writeEvent_pair (_CmajorTestPatch_State& _state, float value) noexcept
    {
        CmajorTestPatch___writeEvent_pair (state_upcast_struct_CmajorTestPatch_St_DNjhj(_state), value);
    }

    void CmajorTestPatch___writeEvent_pair (CmajorTestPatch_State& _state, const float& value) noexcept
    {
        CmajorTestPatch___writeEvent_pair_0 (_state, value);
    }

    void CmajorTestPatch___writeEvent_pair_0 (CmajorTestPatch_State& _state, float value) noexcept
    {
        if (_state.pair_eventCount < int32_t {32})
        {
            _state.pair[_state.pair_eventCount].frame = _state._currentFrame;
            _state.pair[_state.pair_eventCount].type = int32_t {0};
            _state.pair[_state.pair_eventCount].value_0 = value;
        }
        intrinsics::addTo (_state.pair_eventCount, 1);
    }

    void _CmajorTestPatch___writeEvent_pair_0 (_CmajorTestPatch_State& _state, int32_t value) noexcept
    {
        CmajorTestPatch___writeEvent_pair_1 (state_upcast_struct_CmajorTestPatch_St_DNjhj(_state), value);
    }

    void CmajorTestPatch___writeEvent_pair_1 (CmajorTestPatch_State& _state, const int32_t& value) noexcept
    {
        CmajorTestPatch___writeEvent_pair_2 (_state, value);
    }

    void CmajorTestPatch___writeEvent_pair_2 (CmajorTestPatch_State& _state, int32_t value) noexcept
    {
        if (_state.pair_eventCount < int32_t {32})
        {
            _state.pair[_state.pair_eventCount].frame = _state._currentFrame;
            _state.pair[_state.pair_eventCount].type = int32_t {1};
            _state.pair[_state.pair_eventCount].value_1 = value;
        }
        intrinsics::addTo (_state.pair_eventCount, 1);
    }

    void _sendEvent_tempoIn (CmajorTestPatch_State& _state, std_timeline_Tempo value) noexcept
    {
        _CmajorTestPatch__tempoIn (_state._state, value);
    }

    void _CmajorTestPatch__tempoIn (_CmajorTestPatch_State& _state, std_timeline_Tempo newTempo) noexcept
    {
        _state._v_tempo = newTempo.bpm;
    }

    void _sendEvent_timeSignatureIn (CmajorTestPatch_State& _state, std_timeline_TimeSignature value) noexcept
    {
        _CmajorTestPatch__timeSignatureIn (_state._state, value);
    }

    void _CmajorTestPatch__timeSignatureIn (_CmajorTestPatch_State& _state, std_timeline_TimeSignature signature) noexcept
    {
        _state._v_numerator = signature.numerator;
    }

    void _sendEvent_transportIn (CmajorTestPatch_State& _state, std_timeline_TransportState value) noexcept
    {
        _CmajorTestPatch__transportIn (_state._state, value);
    }

    void _CmajorTestPatch__transportIn (_CmajorTestPatch_State& _state, std_timeline_TransportState state) noexcept
    {
        _CmajorTestPatch___writeEvent_playing (_state, std__timeline__isPlaying (state));
    }

    void _CmajorTestPatch___writeEvent_playing (_CmajorTestPatch_State& _state, bool value) noexcept
    {
        CmajorTestPatch___writeEvent_playing (state_upcast_struct_CmajorTestPatch_St_DNjhj(_state), value);
    }

    void CmajorTestPatch___writeEvent_playing (CmajorTestPatch_State& _state, const bool& value) noexcept
    {
        CmajorTestPatch___writeEvent_playing_0 (_state, value);
    }

    void CmajorTestPatch___writeEvent_playing_0 (CmajorTestPatch_State& _state, bool value) noexcept
    {
        if (_state.playing_eventCount < int32_t {32})
        {
            _state.playing[_state.playing_eventCount].frame = _state._currentFrame;
            _state.playing[_state.playing_eventCount].type = int32_t {0};
            _state.playing[_state.playing_eventCount].value_0 = value;
        }
        intrinsics::addTo (_state.playing_eventCount, 1);
    }

    bool std__timeline__isPlaying (const std_timeline_TransportState& this_) noexcept
    {
        return (this_.flags & int32_t {1}) != int32_t {0};
    }

    void _sendEvent_positionIn (CmajorTestPatch_State& _state, std_timeline_Position value) noexcept
    {
        _CmajorTestPatch__positionIn (_state._state, value);
    }

    void _CmajorTestPatch__positionIn (_CmajorTestPatch_State& _state, std_timeline_Position newPosition) noexcept
    {
        _state._v_quarterNote = newPosition.quarterNote;
    }

    void _sendEvent_offset (CmajorTestPatch_State& _state, float value) noexcept
    {
        _CmajorTestPatch__offset (_state._state, value);
    }

    void _CmajorTestPatch__offset (_CmajorTestPatch_State& _state, float newOffset) noexcept
    {
        _state.offsetValue = newOffset;
    }

    void _setValue_gain (CmajorTestPatch_State& _state, float& value, int32_t frames) noexcept
    {
        if (frames == int32_t {0})
        {
            frames = int32_t {1};
        }
        if (_state._v_gain.frames == int32_t {0})
        {
            intrinsics::addTo (_state._activeRamps, 1);
        }
        _state._v_gain.increment = ((value - _state._v_gain.value) / static_cast<float> (frames));
        _state._v_gain.frames = frames;
    }

    void _setValue_mute (CmajorTestPatch_State& _state, bool& value, int32_t frames) noexcept
    {
        _state._v_mute = value;
    }

    void _setValue_mode (CmajorTestPatch_State& _state, int32_t& value, int32_t frames) noexcept
    {
        _state._v_mode = value;
    }

    void _setValue_cutoff (CmajorTestPatch_State& _state, float& value, int32_t frames) noexcept
    {
        if (frames == int32_t {0})
        {
            frames = int32_t {1};
        }
        if (_state._v_cutoff.frames == int32_t {0})
        {
            intrinsics::addTo (_state._activeRamps, 1);
        }
        _state._v_cutoff.increment = ((value - _state._v_cutoff.value) / static_cast<float> (frames));
        _state._v_cutoff.frames = frames;
    }

    void _initialise (CmajorTestPatch_State& _state, int32_t& processorID, int32_t sessionID, double frequency) noexcept
    {
        _CmajorTestPatch___initialise (_state._state, processorID, sessionID, frequency);
    }

    void _CmajorTestPatch___initialise (_CmajorTestPatch_State& _state, int32_t& processorID, int32_t sessionID, double frequency) noexcept
    {
        g__sessionID = sessionID;
        g__frequency = frequency;
    }

    void _advance (CmajorTestPatch_State& _state, CmajorTestPatch_IO& _io, int32_t _frames) noexcept
    {
        _CmajorTestPatch_IO  ioCopy;

        for (;;)
        {
            if (_state._currentFrame == _frames)
            {
                break;
            }
            if (_state._activeRamps != int32_t {0})
            {
                CmajorTestPatch___updateRamps (_state);
                _state._state._v_gain = _state._v_gain.value;
                _state._state._v_cutoff = _state._v_cutoff.value;
            }
            _state._state._v_mute = _state._v_mute;
            _state._state._v_mode = _state._v_mode;
            ioCopy = _CmajorTestPatch_IO {};
            ioCopy.in = _io.in[_state._currentFrame];
            ioCopy.sidechain = _io.sidechain[_state._currentFrame];
            _CmajorTestPatch__main (_state._state, ioCopy);
            _io.out[_state._currentFrame] = ioCopy.out;
            _io.frames[_state._currentFrame] = ioCopy.frames;
            intrinsics::addTo (_state._currentFrame, 1);
        }
        _state._v_tempo = _state._state._v_tempo;
        _state._v_numerator = _state._state._v_numerator;
        _state._v_quarterNote = _state._state._v_quarterNote;
        _state._currentFrame = int32_t {0};
    }

    void CmajorTestPatch___updateRamps (CmajorTestPatch_State& _state) noexcept
    {
        if (_state._v_gain.frames != int32_t {0})
        {
            _state._v_gain.value = (_state._v_gain.value + _state._v_gain.increment);
            intrinsics::addTo (_state._v_gain.frames, -1);
            if (_state._v_gain.frames == int32_t {0})
            {
                intrinsics::addTo (_state._activeRamps, -1);
            }
        }
        if (_state._v_cutoff.frames != int32_t {0})
        {
            _state._v_cutoff.value = (_state._v_cutoff.value + _state._v_cutoff.increment);
            intrinsics::addTo (_state._v_cutoff.frames, -1);
            if (_state._v_cutoff.frames == int32_t {0})
            {
                intrinsics::addTo (_state._activeRamps, -1);
            }
        }
    }

    void _CmajorTestPatch__main (_CmajorTestPatch_State& _state, _CmajorTestPatch_IO& _io) noexcept
    {
        float  scale;
        Vector<float, 2>  _temp;
        float  _temp_0;
        Vector<float, 2>  _temp_1;
        float  _temp_2;
        Vector<float, 2>  _temp_3;
        float  _temp_4;

        for (;;)
        {
            scale = (_state._v_mode == int32_t {1}) ? 0.5f : ((_state._v_mode == int32_t {2}) ? 2.0f : 1.0f);
            if (_state._v_mute)
            {
                _io.out = (_io.out + Vector<float, 2>());
            }
            else
            {
                _temp_0 = _state._v_gain * scale;
                _temp[int32_t {0}] = _temp_0;
                _temp[int32_t {1}] = _temp_0;
                _temp_2 = _state.offsetValue;
                _temp_1[int32_t {0}] = _temp_2;
                _temp_1[int32_t {1}] = _temp_2;
                _temp_4 = _io.sidechain;
                _temp_3[int32_t {0}] = _temp_4;
                _temp_3[int32_t {1}] = _temp_4;
                _io.out = (_io.out + (((_io.in * _temp) + _temp_1) + _temp_3));
            }
            _io.frames = (_io.frames + static_cast<double> (_state.frame));
            intrinsics::addTo (_state.frame, 1);
            return;
        }
    }

    //==============================================================================
    const char* getStringForHandle (uint32_t handle, size_t& stringLength)
    {
        (void) handle; (void) stringLength;
        return "";
    }

    //==============================================================================
    #define OFFSETOF(type, member)   ((size_t)((char *)&(*(type *)nullptr).member))
    static CmajorTestPatch_State& state_upcast_struct_CmajorTestPatch_St_DNjhj (_CmajorTestPatch_State& child) { return *reinterpret_cast<CmajorTestPatch_State*> (reinterpret_cast<char*> (std::addressof (child)) - (OFFSETOF (CmajorTestPatch_State, _state))); }

    //==============================================================================
    int32_t g__sessionID {};
    double g__frequency {};

    //==============================================================================
    #if __clang__
     #pragma clang diagnostic pop
    #elif __GNUC__
     #pragma GCC diagnostic pop
    #else
     #pragma warning (pop)
    #endif
};

