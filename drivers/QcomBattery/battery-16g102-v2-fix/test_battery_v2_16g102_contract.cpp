/*
 * test_battery_v2_16g102_contract.cpp
 *
 * Offline C++17 contract test for the v2 battery core:
 *   - battery-16g102-v2-fix/y35a_iopm_powersource_core_v2.h
 *   - battery-16g102-v2-fix/y35a_pm8916_charger_bms_core_v2.h
 *   - y35a_pm8916_battery_ro_v1.h (pulled in by the two headers above)
 *
 * Mirrors every assertion of v137-m7-and-audio-m1-prep/verify_16g102_battery_contract.cpp:
 *
 * Part A is the same strict 16G102 powerd + SpringBoard parser oracle
 * (A1-A7), unchanged. It proves the oracle itself is still correct.
 *
 * Part B re-runs the 12 gap checks of that audit against the v2 headers.
 * In the v1 audit a GAP_CHECK passed when the defect was present and
 * gaps_confirmed counted 12. Here GAP_CHECK passes when the defect is GONE
 * (the v2 header satisfies the contract), and gaps_confirmed counts the gaps
 * that are still open. Expected result: failures=0 gaps_confirmed=0.
 *
 * Build and run from this directory:
 *   clang++ -std=c++17 -O1 -g -Wall -Wextra -Werror \
 *     -fsanitize=address,undefined -fno-sanitize-recover=all \
 *     -fno-omit-frame-pointer -I.. -I. test_battery_v2_16g102_contract.cpp \
 *     -o test_battery_v2_16g102_contract && ./test_battery_v2_16g102_contract
 */
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../y35a_iopm_powersource_core_v4_v144.h"
#include "../y35a_pm8916_charger_bms_core_v2.h"

namespace {

int g_checks = 0;
int g_failures = 0;
int g_gaps_confirmed = 0;

#define CHECK(expr, label) do { \
    ++g_checks; \
    if (!(expr)) { \
        ++g_failures; \
        std::fprintf(stderr, "FAIL [%s] line %d: %s\n", (label), __LINE__, #expr); \
    } \
} while (0)

/* Passes when the gap is CLOSED in v2. A failure means the gap is still
 * open: it counts as a failure and as one confirmed-open gap. */
#define GAP_CHECK(expr, label) do { \
    ++g_checks; \
    if (!(expr)) { \
        ++g_failures; \
        ++g_gaps_confirmed; \
        std::fprintf(stderr, "FAIL-GAP [%s] line %d: %s\n", (label), __LINE__, #expr); \
    } else { \
        std::printf("  [GAP-CLOSED] %s\n", (label)); \
    } \
} while (0)

/* ---------------------------------------------------------------------- */
/* Minimal CF/OS value model matching 16G102 powerd exact type checks.    */
/*   powerd checks booleans by pointer equality with *kCFBooleanTrue.     */
/*   powerd reads integers via CFNumberGetValue(val, kCFNumberIntType=9). */
/* ---------------------------------------------------------------------- */
enum class OsType {
    Boolean,
    NumberInt,
    String
};

struct OsValue {
    OsType type;
    bool bool_val;
    int32_t int_val;
    std::string str_val;

    static OsValue make_bool(bool b) { return OsValue{OsType::Boolean, b, 0, {}}; }
    static OsValue make_int(int32_t v) { return OsValue{OsType::NumberInt, false, v, {}}; }
    static OsValue make_str(std::string s) { return OsValue{OsType::String, false, 0, std::move(s)}; }
};

using OsDict = std::unordered_map<std::string, OsValue>;

struct RegistryNode {
    std::vector<std::string> class_chain; /* concrete -> ... -> root */
    OsDict props;

    bool is_kind_of(const std::string &cls) const {
        for (const auto &c : class_chain) {
            if (c == cls)
                return true;
        }
        return false;
    }
};

/* Mirrors powerd 0x100021e88..0x100022294, 0x10000b52c..0x10000b8f8,
 * and 0x100004430..0x100004554. */
enum class TempBucket {
    Under25C,
    C25To35,
    C35To40,
    AtLeast40C
};

struct PowerdOutput {
    bool matched_service = false;
    bool battery_installed = false;
    bool parsed_details = false;
    std::string log_message;

    /* Internal flags matching powerd bits */
    bool flag_external_connected = false;       /* bit 0 */
    bool flag_raw_external_connected = false;   /* bit 1 */
    bool flag_external_charge_capable = false;  /* bit 2 */
    bool flag_is_charging = false;              /* bit 3 */
    bool flag_battery_installed = false;        /* bit 5 */
    bool flag_at_critical_level = false;        /* bit 8 */

    /* Published keys */
    std::string power_source_state;
    int32_t raw_current_capacity = 0;
    int32_t raw_max_capacity = 0;
    int32_t published_current_capacity = 0;
    int32_t published_max_capacity = 0;
    bool is_present = false;
    bool is_charging = false;
    bool is_charged = false;            /* pct > 94 (>= 95%) */
    bool is_finishing_charge = false;   /* pct > 98 (>= 99%) */
    bool show_charging_ui = false;      /* requires flag bit 1 */
    int32_t temperature_centi_c = 2000; /* default 0x7d0 = 20.00 C */
    TempBucket temp_bucket = TempBucket::Under25C;
    int32_t voltage_mv = 0;
    int32_t amperage_ma = 0;
    int32_t instant_amperage_ma = 0;
    int32_t cycle_count = 0;
    bool springboard_shows_full = false;
    double springboard_pct = 0.0;
};

static bool cf_is_true_boolean(const OsDict &d, const char *key)
{
    auto it = d.find(key);
    if (it == d.end())
        return false;
    /* Exact 16G102 powerd check: cmp x22, x0 (kCFBooleanTrue pointer eq). */
    return it->second.type == OsType::Boolean && it->second.bool_val;
}

static bool cf_get_int(const OsDict &d, const char *key, int32_t *out)
{
    auto it = d.find(key);
    if (it == d.end() || it->second.type != OsType::NumberInt)
        return false;
    *out = it->second.int_val;
    return true;
}

static TempBucket classify_powerd_temp(int32_t centi_c)
{
    /* powerd 0x1000044ac/0x100004510/0x10000453c: 0x9c4, 0xdac, 0xfa0 */
    if (centi_c < 2500) return TempBucket::Under25C;
    if (centi_c < 3500) return TempBucket::C25To35;
    if (centi_c < 4000) return TempBucket::C35To40;
    return TempBucket::AtLeast40C;
}

static PowerdOutput eval_16g102_powerd_and_sb(const RegistryNode &node)
{
    PowerdOutput out;
    /* 1.1: powerd ONLY matches IOPMPowerSource */
    if (!node.is_kind_of("IOPMPowerSource")) {
        out.matched_service = false;
        out.log_message = "No IOPMPowerSource match";
        return out;
    }
    out.matched_service = true;

    /* 1.2: BatteryInstalled HARD GATE */
    if (!cf_is_true_boolean(node.props, "BatteryInstalled")) {
        out.battery_installed = false;
        out.parsed_details = false;
        out.is_present = false;
        out.log_message = "Battery is not installed\n";
        return out;
    }
    out.battery_installed = true;
    out.parsed_details = true;
    out.flag_battery_installed = true;
    out.is_present = true;

    /* Boolean flags (all pointer-compared to kCFBooleanTrue) */
    out.flag_external_connected = cf_is_true_boolean(node.props, "ExternalConnected");
    out.flag_raw_external_connected = cf_is_true_boolean(node.props, "AppleRawExternalConnected");
    out.flag_external_charge_capable = cf_is_true_boolean(node.props, "ExternalChargeCapable");
    out.flag_is_charging = cf_is_true_boolean(node.props, "IsCharging");
    out.flag_at_critical_level = cf_is_true_boolean(node.props, "AtCriticalLevel");

    out.power_source_state = out.flag_external_connected ? "AC Power" : "Battery Power";
    out.is_charging = out.flag_is_charging;
    /* powerd 0x10000b728..0x10000b754: Show Charging UI depends on bit 1 */
    out.show_charging_ui = out.flag_raw_external_connected && out.flag_external_connected;

    /* CurrentCapacity / MaxCapacity (powerd 0x10000b52c..0x10000b558 & 0x10000b75c) */
    (void)cf_get_int(node.props, "CurrentCapacity", &out.raw_current_capacity);
    (void)cf_get_int(node.props, "MaxCapacity", &out.raw_max_capacity);
    if (out.raw_max_capacity <= 0) {
        out.published_current_capacity = 0;
        out.published_max_capacity = 0;
        out.springboard_pct = 0.0;
    } else {
        double raw_pct = (static_cast<double>(out.raw_current_capacity) * 100.0) /
                         static_cast<double>(out.raw_max_capacity);
        int32_t rounded = static_cast<int32_t>(std::round(raw_pct));
        if (rounded > 100) rounded = 100;
        if (rounded < 0) rounded = 0;
        out.published_current_capacity = rounded;
        out.published_max_capacity = 100;
        out.is_charged = (rounded > 94);
        out.is_finishing_charge = (rounded > 98);

        double ratio = static_cast<double>(out.raw_current_capacity) /
                       static_cast<double>(out.raw_max_capacity);
        if (ratio < 0.0) ratio = 0.0;
        if (ratio > 1.0) ratio = 1.0;
        out.springboard_pct = ratio;
    }

    /* SpringBoard 0x1000a6294..0x1000a62e0: FullyCharged OR pct > 0.999 */
    bool sb_full_key = cf_is_true_boolean(node.props, "FullyCharged");
    out.springboard_shows_full = sb_full_key || (out.springboard_pct > 0.999);

    /* Temperature: centi-Celsius (0.01 C), default 2000 (20.00 C) */
    int32_t temp_in = 2000;
    if (cf_get_int(node.props, "Temperature", &temp_in)) {
        out.temperature_centi_c = temp_in;
    } else {
        out.temperature_centi_c = 2000;
    }
    out.temp_bucket = classify_powerd_temp(out.temperature_centi_c);

    /* Voltage (mV) and Amperage/InstantAmperage (mA) passthrough */
    (void)cf_get_int(node.props, "Voltage", &out.voltage_mv);
    (void)cf_get_int(node.props, "Amperage", &out.amperage_ma);
    (void)cf_get_int(node.props, "InstantAmperage", &out.instant_amperage_ma);
    (void)cf_get_int(node.props, "CycleCount", &out.cycle_count);
    return out;
}

/* v2 serializer: every value comes from the snapshot itself.
 *  - AppleRawExternalConnected uses snapshot.apple_raw_external_connected
 *  - InstantAmperage uses snapshot.instant_amperage_ma
 *  - Temperature is the centi-Celsius value; when temperature_known is 0 the
 *    key is omitted and powerd falls back to 2000 (20.00 C). */
static RegistryNode serialize_v2_safe(const y35a_iopm_ps_snapshot_t &s,
                                      bool temp_known, int32_t temp_centi_c)
{
    RegistryNode n;
    n.class_chain = {"Y35aBatteryPowerSource", "IOPMPowerSource", "IOService", "IORegistryEntry", "OSObject"};
    n.props["BatteryInstalled"] = OsValue::make_bool(s.present != 0);
    n.props["ExternalConnected"] = OsValue::make_bool(s.external_connected != 0);
    n.props["AppleRawExternalConnected"] = OsValue::make_bool(s.apple_raw_external_connected != 0);
    n.props["ExternalChargeCapable"] = OsValue::make_bool(s.external_charge_capable != 0);
    n.props["IsCharging"] = OsValue::make_bool(s.is_charging != 0);
    n.props["FullyCharged"] = OsValue::make_bool(s.fully_charged != 0);
    n.props["AtCriticalLevel"] = OsValue::make_bool(s.at_critical_level != 0);
    n.props["CurrentCapacity"] = OsValue::make_int(static_cast<int32_t>(s.current_capacity));
    n.props["MaxCapacity"] = OsValue::make_int(static_cast<int32_t>(s.max_capacity));
    if (s.voltage_mv > 0u)
        n.props["Voltage"] = OsValue::make_int(static_cast<int32_t>(s.voltage_mv));
    n.props["Amperage"] = OsValue::make_int(s.amperage_ma);
    n.props["InstantAmperage"] = OsValue::make_int(s.instant_amperage_ma);
    n.props["CycleCount"] = OsValue::make_int(static_cast<int32_t>(s.cycle_count));
    if (temp_known)
        n.props["Temperature"] = OsValue::make_int(temp_centi_c);
    return n;
}

/* Converts what the serializer actually published into the
 * y35a_iopm_ps_published_key_t list and runs the core's own published-key
 * validator. Returns its violation bits (0 = the published dictionary
 * satisfies the 16G102 required-key table and types). */
static uint32_t validate_node_published(const RegistryNode &n)
{
    size_t count = 0;
    const y35a_iopm_ps_key_desc_t *desc = y35a_iopm_ps_required_keys(&count);
    std::vector<y35a_iopm_ps_published_key_t> pub;
    for (size_t i = 0; i < count; ++i) {
        auto it = n.props.find(desc[i].name);
        if (it == n.props.end())
            continue;
        y35a_iopm_ps_published_key_t k;
        std::memset(&k, 0, sizeof(k));
        k.name = desc[i].name;
        k.present = 1;
        if (it->second.type == OsType::Boolean) {
            k.kind = Y35A_IOPM_PS_KEY_KIND_BOOL;
            k.bool_value = it->second.bool_val ? 1 : 0;
        } else if (it->second.type == OsType::NumberInt) {
            k.kind = Y35A_IOPM_PS_KEY_KIND_INT;
            k.int_value = it->second.int_val;
        } else {
            k.kind = static_cast<y35a_iopm_ps_key_kind_t>(2); /* wrong type */
        }
        pub.push_back(k);
    }
    return y35a_iopm_ps_validate_published(pub.empty() ? nullptr : &pub[0], pub.size());
}

/* ---------------------------------------------------------------------- */
/* C++17 SFINAE schema traits.                                             */
/* ---------------------------------------------------------------------- */
template <typename T, typename = void>
struct has_temperature : std::false_type {};
template <typename T>
struct has_temperature<T, std::void_t<decltype(std::declval<T>().temperature)>> : std::true_type {};

template <typename T, typename = void>
struct has_temperature_centi_c : std::false_type {};
template <typename T>
struct has_temperature_centi_c<T, std::void_t<decltype(std::declval<T>().temperature_centi_c)>> : std::true_type {};

template <typename T, typename = void>
struct has_apple_raw_external_connected : std::false_type {};
template <typename T>
struct has_apple_raw_external_connected<T, std::void_t<decltype(std::declval<T>().apple_raw_external_connected)>> : std::true_type {};

template <typename T, typename = void>
struct has_instant_amperage_ma : std::false_type {};
template <typename T>
struct has_instant_amperage_ma<T, std::void_t<decltype(std::declval<T>().instant_amperage_ma)>> : std::true_type {};

template <typename T, typename = void>
struct has_temp_c : std::false_type {};
template <typename T>
struct has_temp_c<T, std::void_t<decltype(std::declval<T>().temp_c)>> : std::true_type {};

/* v2 alias of the centi-C field on the charger result. The v1 audit used
 * has_temperature_centi_c for it (the field name it proposed); v2 names it
 * temp_centi_c next to temp_c. */
template <typename T, typename = void>
struct has_temp_centi_c : std::false_type {};
template <typename T>
struct has_temp_centi_c<T, std::void_t<decltype(std::declval<T>().temp_centi_c)>> : std::true_type {};

/* ---------------------------------------------------------------------- */
/* Part A: Strict 16G102 powerd / SpringBoard contract tests              */
/* ---------------------------------------------------------------------- */
static RegistryNode base_valid_node()
{
    RegistryNode n;
    n.class_chain = {"Y35aBatteryPowerSource", "IOPMPowerSource", "IOService"};
    n.props["BatteryInstalled"] = OsValue::make_bool(true);
    n.props["ExternalConnected"] = OsValue::make_bool(true);
    n.props["AppleRawExternalConnected"] = OsValue::make_bool(true);
    n.props["ExternalChargeCapable"] = OsValue::make_bool(true);
    n.props["IsCharging"] = OsValue::make_bool(true);
    n.props["FullyCharged"] = OsValue::make_bool(false);
    n.props["CurrentCapacity"] = OsValue::make_int(68);
    n.props["MaxCapacity"] = OsValue::make_int(100);
    n.props["Temperature"] = OsValue::make_int(2500); /* 25.00 C */
    n.props["Voltage"] = OsValue::make_int(4050);     /* 4050 mV */
    n.props["Amperage"] = OsValue::make_int(520);     /* +520 mA */
    n.props["InstantAmperage"] = OsValue::make_int(520);
    return n;
}

static void test_part_a_powerd_contract()
{
    /* A1: Matching class name must be IOPMPowerSource (or subclass) */
    {
        RegistryNode bad = base_valid_node();
        bad.class_chain = {"AppleSmartBattery", "IOService"};
        PowerdOutput o = eval_16g102_powerd_and_sb(bad);
        CHECK(!o.matched_service, "non-IOPMPowerSource class rejected");

        RegistryNode bad2 = base_valid_node();
        bad2.class_chain = {"AppleARMPMUCharger", "IOService"};
        CHECK(!eval_16g102_powerd_and_sb(bad2).matched_service, "AppleARMPMUCharger alone rejected");

        RegistryNode good = base_valid_node();
        CHECK(eval_16g102_powerd_and_sb(good).matched_service, "IOPMPowerSource subclass accepted");
    }

    /* A2: BatteryInstalled hard gate (OSBoolean true only) */
    {
        RegistryNode missing = base_valid_node();
        missing.props.erase("BatteryInstalled");
        PowerdOutput o = eval_16g102_powerd_and_sb(missing);
        CHECK(!o.battery_installed && !o.parsed_details && o.log_message == "Battery is not installed\n",
              "missing BatteryInstalled rejected");

        RegistryNode num1 = base_valid_node();
        num1.props["BatteryInstalled"] = OsValue::make_int(1);
        o = eval_16g102_powerd_and_sb(num1);
        CHECK(!o.battery_installed && !o.parsed_details, "OSNumber(1) BatteryInstalled rejected");

        RegistryNode str_t = base_valid_node();
        str_t.props["BatteryInstalled"] = OsValue::make_str("true");
        CHECK(!eval_16g102_powerd_and_sb(str_t).battery_installed, "OSString BatteryInstalled rejected");

        RegistryNode bf = base_valid_node();
        bf.props["BatteryInstalled"] = OsValue::make_bool(false);
        CHECK(!eval_16g102_powerd_and_sb(bf).battery_installed, "OSBoolean(false) BatteryInstalled rejected");
    }

    /* A3: All boolean keys reject OSNumber(1) */
    {
        RegistryNode n = base_valid_node();
        n.props["ExternalConnected"] = OsValue::make_int(1);
        n.props["AppleRawExternalConnected"] = OsValue::make_int(1);
        n.props["ExternalChargeCapable"] = OsValue::make_int(1);
        n.props["IsCharging"] = OsValue::make_int(1);
        n.props["FullyCharged"] = OsValue::make_int(1);
        n.props["AtCriticalLevel"] = OsValue::make_int(1);
        n.props["CurrentCapacity"] = OsValue::make_int(50);
        PowerdOutput o = eval_16g102_powerd_and_sb(n);
        CHECK(o.battery_installed, "battery still installed");
        CHECK(!o.flag_external_connected && o.power_source_state == "Battery Power",
              "OSNumber ExternalConnected rejected");
        CHECK(!o.flag_raw_external_connected && !o.show_charging_ui,
              "OSNumber AppleRawExternalConnected rejected -> no charging UI");
        CHECK(!o.flag_external_charge_capable, "OSNumber ExternalChargeCapable rejected");
        CHECK(!o.is_charging, "OSNumber IsCharging rejected");
        CHECK(!o.springboard_shows_full, "OSNumber FullyCharged rejected");
        CHECK(!o.flag_at_critical_level, "OSNumber AtCriticalLevel rejected");
    }

    /* A4: Missing AppleRawExternalConnected kills Show Charging UI bit 1 */
    {
        RegistryNode n = base_valid_node();
        n.props.erase("AppleRawExternalConnected");
        PowerdOutput o = eval_16g102_powerd_and_sb(n);
        CHECK(o.flag_external_connected && o.is_charging && !o.show_charging_ui,
              "missing AppleRawExternalConnected drops bit 1");
    }

    /* A5: Capacity scaling & MaxCapacity > 0 */
    {
        RegistryNode zero_max = base_valid_node();
        zero_max.props["MaxCapacity"] = OsValue::make_int(0);
        PowerdOutput o = eval_16g102_powerd_and_sb(zero_max);
        CHECK(o.published_current_capacity == 0 && o.published_max_capacity == 0,
              "MaxCapacity=0 publishes 0/0");

        RegistryNode mah = base_valid_node();
        mah.props["CurrentCapacity"] = OsValue::make_int(1564);
        mah.props["MaxCapacity"] = OsValue::make_int(2300);
        o = eval_16g102_powerd_and_sb(mah);
        CHECK(o.published_current_capacity == 68 && o.published_max_capacity == 100,
              "mAh ratio rounds to 68%");

        RegistryNode pct95 = base_valid_node();
        pct95.props["CurrentCapacity"] = OsValue::make_int(95);
        o = eval_16g102_powerd_and_sb(pct95);
        CHECK(o.is_charged && !o.is_finishing_charge && !o.springboard_shows_full,
              "95% -> powerd Is Charged=true, Is Finishing=false, SB full=false");

        RegistryNode pct99 = base_valid_node();
        pct99.props["CurrentCapacity"] = OsValue::make_int(99);
        o = eval_16g102_powerd_and_sb(pct99);
        CHECK(o.is_charged && o.is_finishing_charge && !o.springboard_shows_full,
              "99% -> powerd Is Finishing=true, SB fallback pct>0.999 false");

        RegistryNode pct100 = base_valid_node();
        pct100.props["CurrentCapacity"] = OsValue::make_int(100);
        o = eval_16g102_powerd_and_sb(pct100);
        CHECK(o.springboard_shows_full, "100% -> SB fallback pct>0.999 true");
    }

    /* A6: Temperature unit is 0.01 C (centi-Celsius), NOT 0.1 K / 1 C / 0.1 C / 0.01 K */
    {
        RegistryNode def = base_valid_node();
        def.props.erase("Temperature");
        PowerdOutput o = eval_16g102_powerd_and_sb(def);
        CHECK(o.temperature_centi_c == 2000 && o.temp_bucket == TempBucket::Under25C,
              "default Temperature=2000 (20.00 C)");

        struct Case { int32_t val; TempBucket bucket; };
        const Case ok_cases[] = {
            {2499, TempBucket::Under25C},
            {2500, TempBucket::C25To35},
            {3499, TempBucket::C25To35},
            {3500, TempBucket::C35To40},
            {3999, TempBucket::C35To40},
            {4000, TempBucket::AtLeast40C},
        };
        for (const auto &c : ok_cases) {
            RegistryNode n = base_valid_node();
            n.props["Temperature"] = OsValue::make_int(c.val);
            CHECK(eval_16g102_powerd_and_sb(n).temp_bucket == c.bucket, "centi-C bucket edge");
        }

        /* Show exact misinterpretation of wrong units: */
        RegistryNode dK = base_valid_node();
        dK.props["Temperature"] = OsValue::make_int(2732); /* 0.0 C in 0.1 K */
        o = eval_16g102_powerd_and_sb(dK);
        CHECK(o.temp_bucket == TempBucket::C25To35, "0.1 K (0 C = 2732) misread as 27.32 C");

        dK.props["Temperature"] = OsValue::make_int(3182); /* 45.0 C in 0.1 K */
        o = eval_16g102_powerd_and_sb(dK);
        CHECK(o.temp_bucket == TempBucket::C25To35, "0.1 K (45 C = 3182) misses >=40 C bucket!");

        RegistryNode cK = base_valid_node();
        cK.props["Temperature"] = OsValue::make_int(29815); /* 25.0 C in 0.01 K */
        CHECK(eval_16g102_powerd_and_sb(cK).temp_bucket == TempBucket::AtLeast40C,
              "0.01 K (25 C = 29815) overflows into >=40 C bucket");

        RegistryNode whole_c = base_valid_node();
        whole_c.props["Temperature"] = OsValue::make_int(42); /* 42 C as whole C */
        CHECK(eval_16g102_powerd_and_sb(whole_c).temp_bucket == TempBucket::Under25C,
              "1 C (42 C = 42) misread as 0.42 C");

        RegistryNode deci_c = base_valid_node();
        deci_c.props["Temperature"] = OsValue::make_int(420); /* 42.0 C in 0.1 C */
        CHECK(eval_16g102_powerd_and_sb(deci_c).temp_bucket == TempBucket::Under25C,
              "0.1 C (42 C = 420) misread as 4.20 C");
    }

    /* A7: Voltage (mV) and Amperage (signed mA) passthrough */
    {
        RegistryNode n = base_valid_node();
        n.props["Voltage"] = OsValue::make_int(3950);
        n.props["Amperage"] = OsValue::make_int(-420);
        n.props["InstantAmperage"] = OsValue::make_int(-420);
        PowerdOutput o = eval_16g102_powerd_and_sb(n);
        CHECK(o.voltage_mv == 3950 && o.amperage_ma == -420 && o.instant_amperage_ma == -420,
              "mV and signed mA passthrough");
    }
}

/* ---------------------------------------------------------------------- */
/* Part B: 12-gap closure against the v2 headers                           */
/* ---------------------------------------------------------------------- */
static y35a_pm8916_bms_raw_t make_bms(uint16_t soc, uint16_t vbat, uint16_t ibat,
                                      uint16_t temp_raw, int ok = 1)
{
    y35a_pm8916_bms_raw_t b;
    std::memset(&b, 0, sizeof(b));
    b.identity.type = Y35A_PM8916_BATTERY_BMS_EXPECTED_TYPE;
    b.identity.subtype = Y35A_PM8916_BATTERY_BMS_EXPECTED_SUBTYPE;
    b.soc_lsb = static_cast<uint8_t>(soc & 0xffu);
    b.soc_msb = static_cast<uint8_t>((soc >> 8) & 0xffu);
    b.vbat_lsb = static_cast<uint8_t>(vbat & 0xffu);
    b.vbat_msb = static_cast<uint8_t>((vbat >> 8) & 0xffu);
    b.ibat_lsb = static_cast<uint8_t>(ibat & 0xffu);
    b.ibat_msb = static_cast<uint8_t>((ibat >> 8) & 0xffu);
    b.temp_lsb = static_cast<uint8_t>(temp_raw & 0xffu);
    b.temp_msb = static_cast<uint8_t>((temp_raw >> 8) & 0xffu);
    b.ok = ok;
    return b;
}

static y35a_pm8916_lbc_raw_t make_lbc(uint8_t online, uint8_t en = 0x80u, int ok = 1)
{
    y35a_pm8916_lbc_raw_t l;
    std::memset(&l, 0, sizeof(l));
    l.enable_ctl = en;
    l.online = online;
    l.ok = ok;
    return l;
}

static y35a_iopm_ps_aux_t make_aux(int amperage_ma, uint8_t amperage_valid)
{
    y35a_iopm_ps_aux_t a;
    std::memset(&a, 0, sizeof(a));
    a.identity_matches = 1u;
    a.charger_online = 1u;
    a.amperage_ma = amperage_ma;
    a.amperage_valid = amperage_valid;
    a.battery_health = Y35A_IOPM_PS_HEALTH_GOOD;
    a.health_confidence = Y35A_IOPM_PS_CONFIDENCE_HIGH;
    return a;
}

static void test_part_b_v2_headers()
{
    /* B1: compile-time schema gaps are closed */
    GAP_CHECK(has_temperature_centi_c<y35a_iopm_ps_snapshot_t>::value,
              "P0: v2 y35a_iopm_ps_snapshot_t has Temperature (0.01 C)");
    GAP_CHECK(has_apple_raw_external_connected<y35a_iopm_ps_snapshot_t>::value,
              "P0/P1: v2 y35a_iopm_ps_snapshot_t has AppleRawExternalConnected");
    GAP_CHECK(has_instant_amperage_ma<y35a_iopm_ps_snapshot_t>::value,
              "P2: v2 y35a_iopm_ps_snapshot_t has InstantAmperage");
    GAP_CHECK(has_temp_c<y35a_bms_chg_result_t>::value &&
              has_temp_centi_c<y35a_bms_chg_result_t>::value,
              "P0: v2 y35a_bms_chg_result_t exports temp_c and temp_centi_c");

    /* B2: y35a_iopm_ps_evaluate happy path matches 16G102 numeric units */
    {
        y35a_iopm_ps_policy_t pol;
        y35a_iopm_ps_policy_default(&pol);
        pol.charger_online_charge_bit = 0u;
        y35a_pm8916_bms_raw_t bms = make_bms(73u, 3950u, 0x8000u + 500u, 25u, 1);
        y35a_pm8916_lbc_raw_t lbc = make_lbc(0x01u, 0x80u, 1);
        y35a_iopm_ps_result_t res;
        y35a_iopm_ps_evaluate(&bms, &lbc, &pol, nullptr, nullptr, &res);
        CHECK(res.props.present == 1u, "valid bms -> present=1");
        CHECK(res.soc_valid == 0 && res.current_capacity_pct == -1 && res.props.max_capacity == 100u,
              "v4: unverified SOC publishes no CurrentCapacity (max 100)");
        CHECK(res.props.voltage_mv == 3950u, "voltage 3950 mV");
        CHECK(res.props.amperage_ma == 500, "amperage +500 mA");
        CHECK(res.props.external_connected == 1u && res.props.is_charging == 0u,
              "v4: external power with unverified SOC withholds IsCharging");

        /* Default policy: TEMP encoding UNKNOWN -> powerd default 2000 (20.00 C). */
        CHECK(res.temperature_known == 0 && res.props.temperature_centi_c == 2000,
              "UNKNOWN temp scale -> 2000 centi-C, temperature_known=0");
        CHECK((res.status & Y35A_IOPM_PS_STATUS_TEMP_UNVERIFIED) != 0,
              "UNKNOWN temp scale sets TEMP_UNVERIFIED");
        RegistryNode n = serialize_v2_safe(res.props, res.temperature_known != 0,
                                           res.props.temperature_centi_c);
        PowerdOutput po = eval_16g102_powerd_and_sb(n);
        CHECK(po.matched_service && po.battery_installed && po.show_charging_ui &&
              !po.is_charging && po.published_current_capacity == 0 &&
              po.published_max_capacity == 100 && po.temperature_centi_c == 2000 &&
              po.temp_bucket == TempBucket::Under25C && po.voltage_mv == 3950 &&
              po.amperage_ma == 500 && po.instant_amperage_ma == 500,
              "v4 serializer (SOC unverified) omits CurrentCapacity, other 16G102 keys pass");
        CHECK(validate_node_published(n) == 0u, "v2 published keys pass validate_published");
        CHECK(y35a_iopm_ps_validate_result(&res) == 0u, "v2 happy-path result validate_result=0");

        /* Policy declares 0.01 C raw: raw 2500 -> 25.00 C, published as-is. */
        pol.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;
        y35a_pm8916_bms_raw_t bms25 = make_bms(73u, 3950u, 0x8000u + 500u, 2500u, 1);
        y35a_iopm_ps_evaluate(&bms25, &lbc, &pol, nullptr, nullptr, &res);
        CHECK(res.temperature_known == 1 && res.props.temperature_centi_c == 2500,
              "CENTI_C raw 2500 -> 25.00 C, temperature_known=1");
        n = serialize_v2_safe(res.props, res.temperature_known != 0, res.props.temperature_centi_c);
        po = eval_16g102_powerd_and_sb(n);
        CHECK(po.temperature_centi_c == 2500 && po.temp_bucket == TempBucket::C25To35,
              "v2 serializer publishes 2500 centi-C -> C25To35 bucket");
        CHECK(y35a_iopm_ps_validate_result(&res) == 0u, "v2 measured-temp result validate_result=0");
        CHECK(validate_node_published(n) == 0u, "v2 published keys (measured temp) validate=0");

        /* map_temperature edges: negative two's complement, window refusal, disabled window. */
        int32_t centi = 0;
        CHECK(y35a_iopm_ps_map_temperature(0xff9cu, &pol, &centi) == 1 && centi == -100,
              "map_temperature 0xff9c -> -100 centi-C (-1.00 C)");
        CHECK(y35a_iopm_ps_map_temperature(9000u, &pol, &centi) == 0,
              "map_temperature 90.00 C refused by 85 C window");
        pol.temp_min_c = 0;
        pol.temp_max_c = 0;
        CHECK(y35a_iopm_ps_map_temperature(9000u, &pol, &centi) == 1 && centi == 9000,
              "map_temperature 0..0 window disables the plausibility check");
        pol.temp_min_c = -40;
        pol.temp_max_c = 85;
        pol.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_UNKNOWN;
        CHECK(y35a_iopm_ps_map_temperature(2500u, &pol, &centi) == 0,
              "map_temperature UNKNOWN scale never converts");
    }

    /* B3: charger core converts the raw TEMP with the policy encoding and
     * never guesses when the encoding is unknown */
    {
        y35a_bms_chg_policy_t cp;
        y35a_bms_chg_policy_default(&cp);
        cp.charger_online_bit = 0u;
        y35a_iopm_ps_policy_t pp;
        y35a_iopm_ps_policy_default(&pp);
        pp.charger_online_charge_bit = 0u;
        y35a_bms_chg_ctx_t ctx;
        y35a_bms_chg_result_t out;
        y35a_pm8916_lbc_raw_t lbc = make_lbc(0x01u, 0x80u, 1);

        /* 0.01 C raw: 2500 -> 25.00 C */
        cp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;
        y35a_bms_chg_ctx_init(&ctx);
        y35a_pm8916_bms_raw_t b_001c = make_bms(70u, 3950u, 0x8000u, 2500u, 1);
        CHECK(y35a_bms_chg_step(&ctx, &b_001c, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &out) == 0,
              "step 0.01 C ok");
        GAP_CHECK(out.temp_valid == 1u && out.temp_centi_c == 2500 && out.temp_c == 25 &&
                  out.temp_band == Y35A_BMS_CHG_TEMP_NORMAL && out.state == Y35A_BMS_CHG_FAST_CC,
                  "P0: 0.01 C raw (2500) -> temp_valid=1, temp_centi_c=2500, temp_c=25, FAST_CC");

        /* 0.1 C raw: 250 -> 25.0 C */
        cp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_DECI_C;
        y35a_bms_chg_ctx_init(&ctx);
        y35a_pm8916_bms_raw_t b_01c = make_bms(70u, 3950u, 0x8000u, 250u, 1);
        CHECK(y35a_bms_chg_step(&ctx, &b_01c, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &out) == 0,
              "step 0.1 C ok");
        GAP_CHECK(out.temp_valid == 1u && out.temp_centi_c == 2500 && out.temp_c == 25 &&
                  out.temp_band == Y35A_BMS_CHG_TEMP_NORMAL && out.state == Y35A_BMS_CHG_FAST_CC,
                  "P0: 0.1 C raw (250) -> temp_valid=1, temp_centi_c=2500, temp_c=25, FAST_CC");

        /* 0.1 K raw: 2982 -> 25.05 C */
        cp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_DECI_K;
        y35a_bms_chg_ctx_init(&ctx);
        y35a_pm8916_bms_raw_t b_01k = make_bms(70u, 3950u, 0x8000u, 2982u, 1);
        CHECK(y35a_bms_chg_step(&ctx, &b_01k, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &out) == 0,
              "step 0.1 K ok");
        GAP_CHECK(out.temp_valid == 1u && out.temp_centi_c == 2505 && out.temp_c == 25 &&
                  out.temp_band == Y35A_BMS_CHG_TEMP_NORMAL && out.state == Y35A_BMS_CHG_FAST_CC,
                  "P0: 0.1 K raw (2982) -> temp_valid=1, temp_centi_c=2505, temp_c=25, FAST_CC");

        /* 1 C raw: 25 -> 25.00 C (the old whole-degree encoding still works when declared) */
        cp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_WHOLE_C;
        y35a_bms_chg_ctx_init(&ctx);
        y35a_pm8916_bms_raw_t b_1c = make_bms(70u, 3950u, 0x8000u, 25u, 1);
        CHECK(y35a_bms_chg_step(&ctx, &b_1c, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &out) == 0,
              "step 1 C ok");
        GAP_CHECK(out.temp_valid == 1u && out.temp_centi_c == 2500 && out.temp_c == 25 &&
                  out.temp_band == Y35A_BMS_CHG_TEMP_NORMAL && out.state == Y35A_BMS_CHG_FAST_CC,
                  "P0: WHOLE_C raw (25) -> temp_valid=1, temp_centi_c=2500, temp_c=25, FAST_CC");

        /* UNKNOWN (default) encoding: never guessed, invalid temperature */
        y35a_bms_chg_policy_default(&cp);
        cp.charger_online_bit = 0u;
        y35a_bms_chg_ctx_init(&ctx);
        CHECK(y35a_bms_chg_step(&ctx, &b_001c, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &out) == 0,
              "step UNKNOWN scale ok");
        GAP_CHECK(out.temp_valid == 0u && out.state == Y35A_BMS_CHG_FAULT_TEMP &&
                  out.temp_c == 0 && out.temp_centi_c == 0 &&
                  (out.flags & Y35A_BMS_CHG_FLAG_TEMP_INVALID) != 0,
                  "P0: UNKNOWN temp scale -> temp_valid=0, FAULT_TEMP, no guessed temperature");

        /* The result is exported to the IOPMPowerSource snapshot. */
        cp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;
        pp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;
        y35a_bms_chg_ctx_init(&ctx);
        CHECK(y35a_bms_chg_step(&ctx, &b_001c, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &out) == 0,
              "step export ok");
        y35a_iopm_ps_result_t ps_r;
        CHECK(y35a_bms_chg_to_iopm(&out, &b_001c, &lbc, &pp, nullptr, nullptr, &ps_r) == 0,
              "to_iopm export ok");
        GAP_CHECK(ps_r.temperature_known == 1 && ps_r.props.temperature_centi_c == 2500,
                  "P0: to_iopm exports temperature_centi_c=2500 and temperature_known=1");
        RegistryNode n = serialize_v2_safe(ps_r.props, ps_r.temperature_known != 0,
                                           ps_r.props.temperature_centi_c);
        CHECK(eval_16g102_powerd_and_sb(n).temperature_centi_c == 2500,
              "exported temperature reaches powerd as 2500 centi-C");
    }

    /* B4: y35a_bms_chg_step uses the caller's ps_policy */
    {
        y35a_bms_chg_policy_t cp;
        y35a_bms_chg_policy_default(&cp);
        cp.charger_online_bit = 0u;
        y35a_iopm_ps_policy_t pp;
        y35a_iopm_ps_policy_default(&pp);
        pp.soc_is_percent = 0u;
        pp.soc_scale_divisor = 2u;
        pp.vbat_microvolts_per_count = 2000u; /* caller expects 1975 * 2 = 3950 mV */
        pp.charger_online_charge_bit = Y35A_IOPM_PS_CHG_BIT_UNKNOWN; /* differs from cp! */
        pp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;
        cp.temp_scale_enum = (uint8_t)Y35A_IOPM_PS_TEMP_SCALE_CENTI_C;

        /* TEMP raw 2500 = 25.00 C in 0.01 C, which lets the state machine
         * reach FAST_CC with cp.charger_online_bit = 0. */
        y35a_pm8916_bms_raw_t bms = make_bms(140u, 1975u, 0x8000u, 2500u, 1);
        y35a_pm8916_lbc_raw_t lbc = make_lbc(0x01u, 0x80u, 1);
        y35a_bms_chg_ctx_t ctx;
        y35a_bms_chg_result_t chg_r;
        y35a_iopm_ps_result_t ps_r;
        y35a_bms_chg_ctx_init(&ctx);
        CHECK(y35a_bms_chg_step(&ctx, &bms, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &pp, &chg_r) == 0,
              "step with caller ps_policy ok");
        CHECK(y35a_bms_chg_to_iopm(&chg_r, &bms, &lbc, &pp, nullptr, nullptr, &ps_r) == 0,
              "to_iopm ok");

        GAP_CHECK(chg_r.soc_known == 1u && chg_r.raw_soc == 70u && chg_r.soc_filtered == 70u &&
                  ps_r.props.current_capacity == 70u && ps_r.props.voltage_mv == 3950u,
                  "P1: chg_step honours caller ps_policy (soc 140/2=70, vbat 1975*2000 uV=3950 mV)");

        /* NULL or invalid ps_policy is rejected without moving the state machine */
        y35a_bms_chg_ctx_init(&ctx);
        CHECK(y35a_bms_chg_step(&ctx, &bms, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, nullptr, &chg_r) ==
                  Y35A_BMS_CHG_ERR_NULL,
              "step NULL ps_policy -> ERR_NULL");
        y35a_iopm_ps_policy_t bad_pp = pp;
        bad_pp.temp_scale_enum = 99u;
        CHECK(y35a_bms_chg_step(&ctx, &bms, &lbc, Y35A_BMS_CHG_PMIC_STATUS_FAST, &cp, &bad_pp, &chg_r) ==
                  Y35A_BMS_CHG_ERR_POLICY,
              "step invalid ps_policy -> ERR_POLICY");
        CHECK(ctx.steps == 0u && ctx.state == Y35A_BMS_CHG_DISCHARGING,
              "rejected step leaves the state machine unchanged");

        GAP_CHECK(ps_r.props.is_charging == 0u && ps_r.props.external_connected == 0u &&
                  ps_r.props.apple_raw_external_connected == 0u &&
                  (ps_r.status & Y35A_IOPM_PS_STATUS_CHARGING_WITHOUT_EXTERNAL) != 0,
                  "P1: to_iopm never emits IsCharging=1 with ExternalConnected=0");

        /* With the shared charger bit the same step publishes a clean charging state. */
        pp.charger_online_charge_bit = 0u;
        CHECK(y35a_bms_chg_to_iopm(&chg_r, &bms, &lbc, &pp, nullptr, nullptr, &ps_r) == 0,
              "to_iopm with shared charger bit ok");
        GAP_CHECK(ps_r.props.is_charging == 1u && ps_r.props.external_connected == 1u &&
                  ps_r.props.apple_raw_external_connected == 1u &&
                  y35a_iopm_ps_validate_result(&ps_r) == 0u,
                  "P1: charging state carries ExternalConnected=1 and AppleRawExternalConnected=1");

        /* enforce_invariants directly */
        y35a_iopm_ps_snapshot_t snap;
        std::memset(&snap, 0, sizeof(snap));
        snap.present = 1u;
        snap.external_connected = 0u;
        snap.is_charging = 1u;
        snap.max_capacity = Y35A_IOPM_PS_MAX_CAPACITY;
        uint16_t st = Y35A_IOPM_PS_STATUS_OK;
        CHECK(y35a_iopm_ps_enforce_invariants(&snap, &st) == 1 &&
              snap.is_charging == 0u &&
              (st & Y35A_IOPM_PS_STATUS_CHARGING_WITHOUT_EXTERNAL) != 0,
              "enforce_invariants clears IsCharging when ExternalConnected=0");
        snap.is_charging = 1u;
        snap.external_connected = 1u;
        st = Y35A_IOPM_PS_STATUS_OK;
        CHECK(y35a_iopm_ps_enforce_invariants(&snap, &st) == 0 && snap.is_charging == 1u &&
              snap.apple_raw_external_connected == 1u && st == Y35A_IOPM_PS_STATUS_OK,
              "enforce_invariants mirrors AppleRawExternalConnected from ExternalConnected");
    }

    /* B5: failed BMS read stays safe by default; the bring-up override is explicit */
    {
        y35a_iopm_ps_policy_t pol;
        y35a_iopm_ps_policy_default(&pol);
        y35a_iopm_ps_overrides_t ov;
        std::memset(&ov, 0, sizeof(ov));
        ov.present = 1u;
        ov.forced = 1u;
        ov.forced_capacity = 80u;
        ov.location = Y35A_IOPM_PS_LOCATION_UNSPECIFIED;
        y35a_pm8916_bms_raw_t bad_bms = make_bms(0u, 0u, 0x8000u, 25u, 0);
        y35a_iopm_ps_result_t res;
        y35a_iopm_ps_evaluate(&bad_bms, nullptr, &pol, &ov, nullptr, &res);
        GAP_CHECK(res.props.present == 0u && res.state == Y35A_IOPM_PS_STATE_NOT_INSTALLED &&
                  (res.status & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0 &&
                  (res.status & Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE) == 0,
                  "P1-note: bms->ok=0 default -> present=0, NOT_INSTALLED, BMS_READ_FAILED");

        ov.bringup_force_present = 1u;
        y35a_iopm_ps_evaluate(&bad_bms, nullptr, &pol, &ov, nullptr, &res);
        GAP_CHECK(res.props.present == 1u && res.state == Y35A_IOPM_PS_STATE_UNKNOWN &&
                  res.soc_valid == 0 &&
                  (res.status & Y35A_IOPM_PS_STATUS_BRINGUP_PRESENT_OVERRIDE) != 0 &&
                  (y35a_iopm_ps_validate_result(&res) & Y35A_IOPM_PS_VIOL_BRINGUP_PRESENT) != 0,
                  "P1-note: bring-up switch publishes present=1, withholds forced capacity (R9), and is flagged by validate_result");
    }

    /* B6: aux->amperage_ma is no longer dead */
    {
        y35a_iopm_ps_policy_t pol;
        y35a_iopm_ps_policy_default(&pol);
        y35a_pm8916_bms_raw_t bms = make_bms(60u, 3900u, 0x8000u, 25u, 1);
        y35a_iopm_ps_aux_t aux = make_aux(-777, 1u);
        y35a_iopm_ps_result_t res;
        y35a_iopm_ps_evaluate(&bms, nullptr, &pol, nullptr, &aux, &res);
        GAP_CHECK(res.props.amperage_ma == -777 && res.props.instant_amperage_ma == -777 &&
                  res.instant_amperage_known == 1,
                  "P2: aux->amperage_ma (-777, amperage_valid=1) is used and mirrored to InstantAmperage");
        RegistryNode n = serialize_v2_safe(res.props, res.temperature_known != 0,
                                           res.props.temperature_centi_c);
        CHECK(eval_16g102_powerd_and_sb(n).amperage_ma == -777 &&
              eval_16g102_powerd_and_sb(n).instant_amperage_ma == -777,
              "aux amperage -777 reaches powerd as signed mA");

        y35a_iopm_ps_aux_t aux_off = make_aux(-777, 0u);
        y35a_iopm_ps_evaluate(&bms, nullptr, &pol, nullptr, &aux_off, &res);
        CHECK(res.props.amperage_ma == 0 && res.props.instant_amperage_ma == 0,
              "amperage_valid=0 -> IBAT register value (0x8000 = 0 mA), aux ignored");
    }

    /* B7: NULL bms/policy reports NOT_INSTALLED with BMS_READ_FAILED */
    {
        y35a_iopm_ps_result_t res;
        y35a_iopm_ps_evaluate(nullptr, nullptr, nullptr, nullptr, nullptr, &res);
        GAP_CHECK(res.props.present == 0u && res.state == Y35A_IOPM_PS_STATE_NOT_INSTALLED &&
                  (res.status & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0 &&
                  (res.status & Y35A_IOPM_PS_STATUS_POLICY_MISSING) != 0,
                  "P2: evaluate(NULL,NULL) -> present=0, NOT_INSTALLED, BMS_READ_FAILED|POLICY_MISSING");

        y35a_iopm_ps_policy_t pol;
        y35a_iopm_ps_policy_default(&pol);
        y35a_iopm_ps_evaluate(nullptr, nullptr, &pol, nullptr, nullptr, &res);
        GAP_CHECK(res.state == Y35A_IOPM_PS_STATE_NOT_INSTALLED &&
                  (res.status & Y35A_IOPM_PS_STATUS_BMS_READ_FAILED) != 0 &&
                  (res.status & Y35A_IOPM_PS_STATUS_POLICY_MISSING) == 0,
                  "P2: evaluate(NULL, valid policy) -> NOT_INSTALLED, BMS_READ_FAILED only");

        y35a_pm8916_bms_raw_t bms = make_bms(60u, 3900u, 0x8000u, 25u, 1);
        y35a_iopm_ps_evaluate(&bms, nullptr, nullptr, nullptr, nullptr, &res);
        GAP_CHECK(res.state == Y35A_IOPM_PS_STATE_NOT_INSTALLED &&
                  (res.status & Y35A_IOPM_PS_STATUS_POLICY_MISSING) != 0,
                  "P2: evaluate(valid bms, NULL policy) -> NOT_INSTALLED, POLICY_MISSING");
    }

    /* B8: 99% threshold difference vs SpringBoard fallback (unchanged by design) */
    {
        y35a_iopm_ps_policy_t pol;
        y35a_iopm_ps_policy_default(&pol);
        pol.charger_online_charge_bit = 0u;
        y35a_pm8916_bms_raw_t bms = make_bms(99u, 4340u, 0x8000u, 25u, 1);
        y35a_pm8916_lbc_raw_t lbc = make_lbc(0x01u, 0x80u, 1);
        y35a_iopm_ps_result_t res;
        y35a_iopm_ps_evaluate(&bms, &lbc, &pol, nullptr, nullptr, &res);
        CHECK(res.props.fully_charged == 0u && res.props.is_charging == 0u && res.soc_valid == 0,
              "v4: 99% with unverified SOC leaves fully_charged=0 and is_charging=0");
        y35a_iopm_ps_snapshot_t lv;
        std::memset(&lv, 0, sizeof(lv));
        lv.current_capacity = 99u;
        lv.max_capacity = 100u;
        y35a_iopm_ps_levels(&lv, &pol, 0u);
        CHECK(lv.fully_charged == 1u, "levels: measured 99% is fully_charged (threshold unchanged)");
    }

    /* B9: 16G102 required-key table and published-key validator */
    {
        size_t count = 0;
        const y35a_iopm_ps_key_desc_t *keys = y35a_iopm_ps_required_keys(&count);
        GAP_CHECK(count == 14u && keys != nullptr, "16G102 required-key table has 14 keys");
        bool has_bi = false, has_cc = false, has_mc = false, has_ec = false, has_ic = false;
        bool has_are = false, has_temp = false, has_amp = false, has_ia = false;
        for (size_t i = 0; i < count; ++i) {
            if (y35a_iopm_ps_str_eq(keys[i].name, "BatteryInstalled")) {
                has_bi = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_BOOL && keys[i].required == 1u;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "CurrentCapacity")) {
                has_cc = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_INT && keys[i].required == 1u;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "MaxCapacity")) {
                has_mc = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_INT && keys[i].required == 1u;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "ExternalConnected")) {
                has_ec = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_BOOL && keys[i].required == 1u;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "IsCharging")) {
                has_ic = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_BOOL && keys[i].required == 1u;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "AppleRawExternalConnected")) {
                has_are = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_BOOL;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "Temperature")) {
                has_temp = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_INT && keys[i].present_if_absent == 1u;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "Amperage")) {
                has_amp = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_INT;
            } else if (y35a_iopm_ps_str_eq(keys[i].name, "InstantAmperage")) {
                has_ia = keys[i].kind == Y35A_IOPM_PS_KEY_KIND_INT;
            }
        }
        CHECK(has_bi && has_cc && has_mc && has_ec && has_ic,
              "hard-gate keys are required with the right CF type");
        CHECK(has_are && has_temp && has_amp && has_ia,
              "AppleRawExternalConnected / Temperature / Amperage / InstantAmperage are listed");
        CHECK(Y35A_IOPM_PS_KEY_TEMP_DEFAULT_CENTI_C == 2000 &&
              Y35A_IOPM_PS_TEMP_DEFAULT_CENTI_C == 2000 &&
              Y35A_IOPM_PS_TEMP_CENTI_PER_C == 100,
              "Temperature constants: 0.01 C, default 2000");

        /* Published-key validator: a clean dictionary passes, a wrong type or a
         * non-positive MaxCapacity fails with the documented bit. */
        RegistryNode good = base_valid_node();
        CHECK(validate_node_published(good) == 0u, "published-key validator accepts a clean node");
        RegistryNode bad_type = good;
        bad_type.props["BatteryInstalled"] = OsValue::make_int(1);
        CHECK((validate_node_published(bad_type) & (1u << 16)) != 0u,
              "published-key validator flags OSNumber BatteryInstalled");
        RegistryNode bad_max = good;
        bad_max.props["MaxCapacity"] = OsValue::make_int(0);
        CHECK((validate_node_published(bad_max) & Y35A_IOPM_PS_VIOL_MAX_CAPACITY_ZERO) != 0u,
              "published-key validator flags MaxCapacity=0");
        RegistryNode missing = good;
        missing.props.erase("BatteryInstalled");
        CHECK((validate_node_published(missing) & Y35A_IOPM_PS_VIOL_MISSING_BATTERY_INSTALLED) != 0u,
              "published-key validator flags missing BatteryInstalled");

        /* Snapshot validator: MaxCapacity=0 is a violation and enforce_invariants repairs it. */
        y35a_iopm_ps_snapshot_t snap;
        std::memset(&snap, 0, sizeof(snap));
        snap.present = 1u;
        snap.max_capacity = 0u;
        CHECK((y35a_iopm_ps_validate(&snap) & Y35A_IOPM_PS_VIOL_MAX_CAPACITY_ZERO) != 0u,
              "validate() flags MaxCapacity=0");
        uint16_t st = Y35A_IOPM_PS_STATUS_OK;
        (void)y35a_iopm_ps_enforce_invariants(&snap, &st);
        CHECK(snap.max_capacity == 100u && y35a_iopm_ps_validate(&snap) == 0u,
              "enforce_invariants repairs MaxCapacity=0 to 100");
    }
}

/* ---------------------------------------------------------------------- */
/* Source scan: the v2 headers stay pure (no hardware access, no alloc)    */
/* ---------------------------------------------------------------------- */
static std::string source_path(const char *name)
{
    std::string file = __FILE__;
    size_t pos = file.find_last_of("/\\");
    std::string dir = (pos == std::string::npos) ? "." : file.substr(0, pos);
    std::string local = dir + "/" + name;
    if (std::ifstream(local, std::ios::binary).good()) {
        return local;
    }
    return dir + "/../" + name;
}

static std::string read_text_file(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return std::string();
    }
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

static std::string strip_comments_and_literals(const std::string &src)
{
    enum State { CODE, LINE_COMMENT, BLOCK_COMMENT, STRING, CHAR_LIT };
    State state = CODE;
    std::string out;
    out.reserve(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        char c = src[i];
        char next = (i + 1 < src.size()) ? src[i + 1] : '\0';
        switch (state) {
        case CODE:
            if (c == '/' && next == '/') {
                state = LINE_COMMENT;
                out.push_back(' ');
                ++i;
            } else if (c == '/' && next == '*') {
                state = BLOCK_COMMENT;
                out.push_back(' ');
                ++i;
            } else if (c == '"') {
                state = STRING;
                out.push_back(' ');
            } else if (c == '\'') {
                state = CHAR_LIT;
                out.push_back(' ');
            } else {
                out.push_back(c);
            }
            break;
        case LINE_COMMENT:
            if (c == '\n') {
                state = CODE;
                out.push_back('\n');
            }
            break;
        case BLOCK_COMMENT:
            if (c == '*' && next == '/') {
                state = CODE;
                out.push_back(' ');
                ++i;
            } else if (c == '\n') {
                out.push_back('\n');
            }
            break;
        case STRING:
            if (c == '\\' && next != '\0') {
                ++i;
            } else if (c == '"') {
                state = CODE;
                out.push_back(' ');
            }
            break;
        case CHAR_LIT:
            if (c == '\\' && next != '\0') {
                ++i;
            } else if (c == '\'') {
                state = CODE;
                out.push_back(' ');
            }
            break;
        }
    }
    return out;
}

static std::string ascii_lower(std::string s)
{
    for (char &c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

static std::string without_space(const std::string &s)
{
    std::string out;
    for (char c : s) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            out.push_back(c);
        }
    }
    return out;
}

static std::set<std::string> identifiers(const std::string &code)
{
    std::set<std::string> ids;
    std::string cur;
    for (char c : code) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') {
            cur.push_back(c);
        } else if (!cur.empty()) {
            ids.insert(ascii_lower(cur));
            cur.clear();
        }
    }
    if (!cur.empty()) {
        ids.insert(ascii_lower(cur));
    }
    return ids;
}

/* Every "static" token in code must be followed by "inline" or "const", so no
 * mutable file-scope state can exist. */
static bool only_static_inline_or_const(const std::string &lower_code)
{
    size_t pos = 0;
    while ((pos = lower_code.find("static", pos)) != std::string::npos) {
        size_t j = pos + 6;
        while (j < lower_code.size() && std::isspace(static_cast<unsigned char>(lower_code[j])))
            ++j;
        if (lower_code.compare(j, 6, "inline") != 0 && lower_code.compare(j, 5, "const") != 0)
            return false;
        pos = j;
    }
    return true;
}

static void test_source_zero_hardware()
{
    /* ---- y35a_iopm_powersource_core_v2.h ---- */
    {
        const std::string path = source_path("../y35a_iopm_powersource_core_v4_v144.h");
        const std::string src = read_text_file(path);
        CHECK(!src.empty(), "v4 powersource header is readable");
        if (src.empty()) {
            std::fprintf(stderr, "could not read header source: %s\n", path.c_str());
        } else {
            const std::string code = strip_comments_and_literals(src);
            const std::string lower = ascii_lower(code);
            const std::string flat = without_space(code);
            const std::set<std::string> ids = identifiers(code);

            CHECK(lower.find("mmio") == std::string::npos, "PS v2: no mmio");
            CHECK(lower.find("write") == std::string::npos, "PS v2: no write");
            {
                /* The only SPMI token allowed is the read-only callback type
                 * reused from the probe header as the parameter of
                 * y35a_iopm_ps_sample; no bus or register accessor. */
                CHECK(lower.find("y35a_spmi_read_fn read_fn") != std::string::npos,
                      "PS v2: callback type appears only as the sample parameter");
                std::string without_cb = lower;
                const std::string cb = "y35a_spmi_read_fn";
                for (size_t p = without_cb.find(cb); p != std::string::npos;
                     p = without_cb.find(cb)) {
                    without_cb.erase(p, cb.size());
                }
                CHECK(without_cb.find("spmi") == std::string::npos,
                      "PS v2: no other spmi token");
            }
            CHECK(lower.find("register") == std::string::npos, "PS v2: no register keyword");
            CHECK(lower.find("asm") == std::string::npos, "PS v2: no asm");
            CHECK(lower.find("0200f000") == std::string::npos, "PS v2: no MMIO address");
            CHECK(ids.find("volatile") == ids.end(), "PS v2: no volatile");
            CHECK(lower.find("malloc") == std::string::npos, "PS v2: no malloc");
            CHECK(lower.find("calloc") == std::string::npos, "PS v2: no calloc");
            CHECK(lower.find("realloc") == std::string::npos, "PS v2: no realloc");
            CHECK(lower.find("alloc") == std::string::npos, "PS v2: no alloc");
            CHECK(lower.find("free(") == std::string::npos, "PS v2: no free(");
            CHECK(lower.find("new") == std::string::npos, "PS v2: no new");
            CHECK(lower.find("delete") == std::string::npos, "PS v2: no delete");
            CHECK(lower.find("stdio") == std::string::npos, "PS v2: no stdio");
            CHECK(lower.find("stdlib") == std::string::npos, "PS v2: no stdlib");
            CHECK(lower.find("assert") == std::string::npos, "PS v2: no assert");
            CHECK(lower.find("pthread") == std::string::npos, "PS v2: no pthread");
            CHECK(lower.find("mutex") == std::string::npos, "PS v2: no mutex");
            CHECK(lower.find("uintptr") == std::string::npos, "PS v2: no uintptr cast");

            CHECK(src.find("#include <stddef.h>") != std::string::npos, "PS v2: includes stddef.h");
            CHECK(src.find("#include <stdint.h>") != std::string::npos, "PS v2: includes stdint.h");
            CHECK(src.find("#include \"y35a_pm8916_battery_ro_v1.h\"") != std::string::npos,
                  "PS v2: includes the read-only probe header");
            {
                size_t n_include = 0;
                size_t p = 0;
                while ((p = src.find("#include", p)) != std::string::npos) {
                    ++n_include;
                    p += 8;
                }
                CHECK(n_include == 4u, "PS v4: exactly 4 includes (stddef, stdint, RO probe, macro-only verified-inputs gate)");
                CHECK(src.find("#include \"y35a_batt_verified_inputs_gate_v144.h\"") != std::string::npos,
                      "PS v4: the fourth include is the macro-only verified-inputs gate");
            }
            CHECK(src.find("extern \"C\"") != std::string::npos, "PS v2: extern C linkage");
            CHECK(flat.find("extern{") != std::string::npos, "PS v2: extern block present");
            CHECK(only_static_inline_or_const(lower),
                  "PS v2: every static is inline or const (no mutable file-scope state)");
            CHECK(flat.find("staticinline") != std::string::npos, "PS v2: functions are static inline");

            CHECK(src.find("kIOPMPSCurrentCapacityKey") != std::string::npos, "PS v2: cites CurrentCapacity key");
            CHECK(src.find("kIOPMPSMaxCapacityKey") != std::string::npos, "PS v2: cites MaxCapacity key");
            CHECK(src.find("kIOPMPSBatteryInstalledKey") != std::string::npos, "PS v2: cites BatteryInstalled key");
            CHECK(src.find("kIOPMPSExternalConnectedKey") != std::string::npos, "PS v2: cites ExternalConnected key");
            CHECK(src.find("kIOPMPSIsChargingKey") != std::string::npos, "PS v2: cites IsCharging key");
            CHECK(src.find("AppleRawExternalConnected") != std::string::npos, "PS v2: cites AppleRawExternalConnected");
            CHECK(src.find("InstantAmperage") != std::string::npos, "PS v2: cites InstantAmperage");
            CHECK(src.find("Temperature") != std::string::npos, "PS v2: cites Temperature");

            CHECK(flat.find("y35a_iopm_ps_required_keys") != std::string::npos,
                  "PS v2: required-key table present");
            CHECK(flat.find("y35a_iopm_ps_validate_published") != std::string::npos,
                  "PS v2: published-key validator present");
            CHECK(flat.find("y35a_iopm_ps_enforce_invariants") != std::string::npos,
                  "PS v2: invariant gate present");
        }
    }

    /* ---- y35a_pm8916_charger_bms_core_v2.h ---- */
    {
        const std::string path = source_path("y35a_pm8916_charger_bms_core_v2.h");
        const std::string src = read_text_file(path);
        CHECK(!src.empty(), "v2 charger header is readable");
        if (src.empty()) {
            std::fprintf(stderr, "could not read header source: %s\n", path.c_str());
        } else {
            const std::string code = strip_comments_and_literals(src);
            const std::string lower = ascii_lower(code);
            const std::string flat = without_space(code);
            const std::set<std::string> ids = identifiers(code);

            const char *forbidden_sub[] = {"write", "mmio", "spmi", "malloc", "calloc",
                                           "realloc", "free", "0200f000", "0x200f000",
                                           "volatile", "new", "delete", "stdio", "stdlib",
                                           "assert", "uintptr"};
            std::set<std::string> hits;
            for (const std::string &id : ids) {
                std::string low = ascii_lower(id);
                for (const char *f : forbidden_sub) {
                    if (low.find(f) != std::string::npos)
                        hits.insert(id);
                }
            }
            for (const std::string &h : hits)
                std::fprintf(stderr, "  forbidden identifier: %s\n", h.c_str());
            CHECK(hits.empty(), "CHG v2: no forbidden identifier");

            CHECK(src.find("#include <stddef.h>") != std::string::npos, "CHG v2: includes stddef.h");
            CHECK(src.find("#include <stdint.h>") != std::string::npos, "CHG v2: includes stdint.h");
            CHECK(src.find("#include \"y35a_iopm_powersource_core_v4_v144.h\"") != std::string::npos,
                  "CHG v2: includes the v4 powersource core");
            CHECK(src.find("#include \"y35a_pm8916_battery_ro_v1.h\"") != std::string::npos,
                  "CHG v2: includes the read-only probe header");
            {
                size_t n_include = 0;
                size_t p = 0;
                while ((p = src.find("#include", p)) != std::string::npos) {
                    ++n_include;
                    p += 8;
                }
                CHECK(n_include == 4u, "CHG v2: exactly 4 includes");
            }
            CHECK(src.find("extern \"C\"") != std::string::npos, "CHG v2: extern C linkage");
            CHECK(only_static_inline_or_const(lower),
                  "CHG v2: every static is inline or const (no mutable file-scope state)");
            {
                size_t n_extern = 0;
                size_t p = 0;
                while ((p = code.find("extern", p)) != std::string::npos) {
                    ++n_extern;
                    p += 6;
                }
                CHECK(n_extern == 1u, "CHG v2: only the extern C block");
            }
            {
                bool callback = false;
                for (size_t i = 0; i + 2 < code.size(); ++i) {
                    unsigned char n = static_cast<unsigned char>(code[i + 2]);
                    if (code[i] == '(' && code[i + 1] == '*' &&
                        (std::isalpha(n) || n == '_')) {
                        size_t j = i + 2;
                        while (j < code.size() &&
                               (std::isalnum(static_cast<unsigned char>(code[j])) || code[j] == '_'))
                            ++j;
                        if (j + 1 < code.size() && code[j] == ')' && code[j + 1] == '(')
                            callback = true;
                    }
                }
                CHECK(!callback, "CHG v2: no function pointer callback declarator");
                CHECK(code.find("(*state") != std::string::npos,
                      "CHG v2: the (*state dereference is not a callback");
            }
            CHECK(flat.find("y35a_bms_chg_step") != std::string::npos, "CHG v2: step present");
            CHECK(flat.find("y35a_bms_chg_to_iopm") != std::string::npos, "CHG v2: to_iopm present");
            CHECK(flat.find("consty35a_iopm_ps_policy_t*ps_policy") != std::string::npos,
                  "CHG v2: step takes the caller ps_policy");
            CHECK(flat.find("staticinlineinty35a_bms_chg_step(") != std::string::npos,
                  "CHG v2: step is static inline int");
            CHECK(lower.find("y35a_iopm_ps_policy_default") == std::string::npos,
                  "CHG v2: step no longer builds a hard-coded default policy");
            CHECK(lower.find("vbat_microvolts_per_count=") == std::string::npos,
                  "CHG v2: no hard-coded microvolts per count");
            CHECK(lower.find("outb") == std::string::npos && lower.find("outl") == std::string::npos &&
                  lower.find("writel") == std::string::npos,
                  "CHG v2: no register write helpers");
            CHECK(lower.find("asm") == std::string::npos, "CHG v2: no asm");
            CHECK(src.find("UNVERIFIED_ON_PD1502") != std::string::npos,
                  "CHG v2: keeps the unverified markers");
        }
    }
}

} /* namespace */

int main()
{
    test_part_a_powerd_contract();
    test_part_b_v2_headers();
    test_source_zero_hardware();
    std::printf("test_battery_v2_16g102_contract: checks=%d failures=%d gaps_confirmed=%d\n",
                g_checks, g_failures, g_gaps_confirmed);
    return (g_failures == 0 && g_gaps_confirmed == 0) ? 0 : 1;
}
