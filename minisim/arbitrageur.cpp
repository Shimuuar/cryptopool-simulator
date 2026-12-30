#include "arbitrageur.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>


// ----------------------------------------------------------------
// Models
// ----------------------------------------------------------------

static void read_array(const JSON::ref& j, std::vector<money>& out) {
    out.clear();
    for (int k = 0; k < j.size(); k++) {
        out.push_back((money)j[k]);
    }
}

void ArbModel::read(const JSON::ref& j) {
    read_array(j["arrival"]["excess_bp"], e_edges);
    read_array(j["arrival"]["prob"],      e_prob);
    read_array(j["packet"]["need"],       n_edges);
    read_array(j["packet"]["fraction"],   n_frac);
    if (e_prob.size() != e_edges.size() + 1 || n_frac.size() != n_edges.size() + 1) {
        throw std::runtime_error("arb_model: each table needs one more value than edges");
    }
    on = true;
}

money ArbModel::look(const std::vector<money>& edges, const std::vector<money>& v, money x) {
    size_t k = 0;
    while (k < edges.size() && x > edges[k]) {
        k++;
    }
    return v[k];
}

money ArbModel::share(money excess_bp, money need_usd, money u) const {
    if (u >= look(e_edges, e_prob, excess_bp)) {
        return 0;
    }
    // A share above 1 would trade past the band edge: a losing trade
    return std::min(look(n_edges, n_frac, need_usd), 1.L);
}


void ArbTwo::read(const JSON::ref& j) {
    a_s = j["small_arrival"];
    cap = j["small_cap_usd"];
    a_l = j["large_arrival"];
    f   = j["large_fraction"];
    present = j.contains("large_present") ? (money)j["large_present"] : 1.L;
    if (a_s < 0 || a_s > 1 || a_l < 0 || a_l > 1 || f < 0 || f > 1 || cap < 0 || present < 0 || present > 1) {
        throw std::runtime_error("arb_two_type: probabilities, fraction and presence must be in [0,1], cap >= 0");
    }
    on = true;
}

money ArbTwo::share(money need_usd, money u_small, money u_large) const {
    money s = 0;
    if (u_small < a_s) {
        s = need_usd > cap ? cap / need_usd : 1.L;
    }
    if (u_large < a_l * present && f > s) {
        s = f;
    }
    return s;
}


void ArbProfit::read(const JSON::ref& j) {
    types.clear();
    for (int k = 0; k < j["types"].size(); k++) {
        const JSON::ref q = j["types"][k];
        ArbProfitType t;
        t.nbar = q["nbar"];
        t.cbar = q["cbar_usd"];
        if (q.contains("rho"))      t.rho     = q["rho"];
        if (q.contains("h_bp"))     t.h       = (money)q["h_bp"] * 1e-4L;
        if (q.contains("kap"))      t.kap     = q["kap"];
        if (q.contains("clip_usd")) t.Q       = q["clip_usd"];
        if (q.contains("present"))  t.present = q["present"];
        if (t.nbar < 0 || t.cbar < 0 || t.rho < -1 || t.h < 0 || t.kap < 0 || t.Q < 0 || t.present < 0 || t.present > 1) {
            throw std::runtime_error("arb_profit: nbar, cbar_usd, h_bp, kap, clip_usd >= 0, rho >= -1, present in [0,1]");
        }
        types.push_back(t);
    }
    if (types.empty()) {
        throw std::runtime_error("arb_profit: needs at least one type");
    }
    on = true;
}

// Trading q dollars earns e*q - e*q^2/(2N) - h*q - k*q^2/2: the gap closes
// linearly as q approaches N, and hedging costs h per dollar plus k*q.
// The trader arrives with p = present * (1 - exp(-nbar * G * (1 + rho*prev))),
// where G = pi/(pi + cbar) is the share of noticing traders whose fixed
// cost is below the profit pi.
money ArbProfit::share(size_t k, money e, money N, bool prev, money u) const {
    const ArbProfitType& t = types[k];
    if (!(e > t.h) || !(N > 0)) {
        return 0;
    }
    const money kk = t.kap * 1e-9L; // kap bp at $100k -> per dollar
    const money q  = std::min(std::min(N * (e - t.h) / (e + kk * N), t.Q), N);
    const money pi = e * q - e * q * q / (2 * N) - t.h * q - kk * q * q / 2;
    if (!(pi > 0) || !(q > 0)) {
        return 0;
    }
    const money G = t.cbar > 0 ? pi / (pi + t.cbar) : 1.L;
    const money p = t.present * (1.L - expl(-t.nbar * G * (1.L + t.rho * (prev ? 1.L : 0.L))));
    return u < p ? q / N : 0;
}


// ----------------------------------------------------------------
// Arbitrageur
// ----------------------------------------------------------------

Arbitrageur::Arbitrageur(const JSON& jconf) {
    u64 seed = 1;
    if (jconf.contains("arb_fraction"))    arb_fraction    = jconf["arb_fraction"];
    if (jconf.contains("usd_per_unit"))    usd_per_unit    = jconf["usd_per_unit"];
    if (jconf.contains("real_pool_value")) real_pool_value = jconf["real_pool_value"];
    if (jconf.contains("arb_cost_usd"))    arb_cost_usd    = jconf["arb_cost_usd"];
    for (const char* key : {"arb_model", "arb_two_type", "arb_profit"}) {
        if (!jconf.contains(key)) {
            continue;
        }
        const JSON::ref j = jconf[key];
        if (key == std::string("arb_model"))    arb_model.read(j);
        if (key == std::string("arb_two_type")) arb_two.read(j);
        if (key == std::string("arb_profit"))   arb_profit.read(j);
        if (j.contains("seed")) {
            seed = (u64)(double)j["seed"];
        }
    }
    if (jconf.contains("schedule")) {
        const JSON::ref js = jconf["schedule"];
        for (int k = 0; k < js.size(); k++) {
            const JSON::ref j = js[k];
            for (const char* key : {"fee", "lp_profit_fraction", "adjustment_step", "boost_rate", "repeg"}) {
                if (j.contains(key)) {
                    throw std::runtime_error(std::string("schedule: key '") + key + "' is not supported by minisim");
                }
            }
            ScheduleEntry e;
            e.t = (u64)(double)j["t"];
            if (j.contains("arb_fraction"))      { e.has_fraction = true; e.fraction = j["arb_fraction"]; }
            if (j.contains("arb_model"))         e.model.read(j["arb_model"]);
            if (j.contains("arb_two_type"))      e.two.read(j["arb_two_type"]);
            if (j.contains("arb_profit"))        e.profit.read(j["arb_profit"]);
            if (j.contains("arb_large_present")) { e.has_present  = true; e.present  = j["arb_large_present"]; }
            if (j.contains("usd_per_unit"))      { e.has_upu      = true; e.upu      = j["usd_per_unit"]; }
            if (j.contains("real_pool_value"))   { e.has_rpv      = true; e.rpv      = j["real_pool_value"]; }
            if (!schedule.empty() && e.t < schedule.back().t) {
                throw std::runtime_error("schedule entries must be in ascending order of t");
            }
            schedule.push_back(std::move(e));
        }
    }
    check();
    rng.seed(seed);
}

void Arbitrageur::check() const {
    if (arb_fraction < 0 || arb_fraction > 1) {
        throw std::runtime_error("arb_fraction must be in [0,1]");
    }
    if (arb_two.present < 0 || arb_two.present > 1) {
        throw std::runtime_error("arb_large_present must be in [0,1]");
    }
    if (arb_profit.on + arb_two.on + arb_model.on > 1) {
        throw std::runtime_error("only one of arb_model, arb_two_type and arb_profit can be in force");
    }
}

void Arbitrageur::apply(const ScheduleEntry& e) {
    if (e.has_fraction) arb_fraction    = e.fraction;
    if (e.model.on)     arb_model       = e.model;
    if (e.two.on)       arb_two         = e.two;
    if (e.profit.on)    arb_profit      = e.profit;
    if (e.has_present)  arb_two.present = e.present;
    if (e.has_upu)      usd_per_unit    = e.upu;
    if (e.has_rpv)      real_pool_value = e.rpv;
    check();
}

int Arbitrageur::turns() const {
    return arb_profit.on ? (int)arb_profit.types.size() : 1;
}

void Arbitrageur::beginStep(u64 t, const AMMState& amm) {
    while (next_sched < schedule.size() && t >= schedule[next_sched].t) {
        apply(schedule[next_sched++]);
    }
    // Pool value at its price scale, as in the on-chain tables
    if (real_pool_value > 0) {
        usd_per_unit = real_pool_value / (amm.xs[0] + amm.xs[1] * amm.price[1]);
    }
    // Draws for this step, whether or not a trade is possible
    auto draw = [&]() { return std::generate_canonical<money, 64>(rng); };
    u_types.resize(arb_profit.types.size());
    for (auto& u : u_types) {
        u = arb_profit.on ? draw() : 0.L;
    }
    u_table = arb_model.on ? draw() : 0.L;
    u_small = arb_two.on   ? draw() : 0.L;
    u_large = arb_two.on   ? draw() : 0.L;
    //
    prev_dir = step_dir;
    step_dir = 0;
}

money Arbitrageur::share(int turn, const ArbGap& g) {
    const int   dir        = g.need.i_buy == 0 ? 1 : -1; // +1: outside price above the pool's
    const money need_coin0 = g.need.i_buy == 0 ? g.need.buy : g.need.buy * g.ext_price;
    const money need_usd   = need_coin0 * usd_per_unit;
    auto excess = [&]() { // Beyond the band edge, as a fraction
        return std::fabs(logl(g.ext_price / g.pool.price)) + logl(1.L - g.fee.computeFee(g.pool.amm));
    };

    money s;
    if (arb_profit.on) {
        s = arb_profit.share(turn, excess(), need_usd, prev_dir == dir, u_types[turn]);
    } else if (arb_two.on) {
        s = arb_two.share(need_usd, u_small, u_large);
    } else if (arb_model.on) {
        s = arb_model.share(excess() * 1e4L, need_usd, u_table) * arb_fraction;
    } else {
        s = arb_fraction;
    }

    // Cost add-on: the fill actually made, after the pool's fee, must earn
    // more than the cost at the outside price (coin 0 received minus paid)
    if (s > 0 && arb_cost_usd > 0) {
        const Trade  trade = s < 1 ? Trade(s * g.need.buy, g.need.i_buy, g.need.i_sell, g.pool.amm, g.curve) : g.need;
        const Trade  tf    = trade.applyFee(g.fee.computeTradeFee(g.pool.amm, trade));
        auto value = [&](int i) { return i == 0 ? 1.L : g.ext_price; };
        const money  gain  = tf.sell * value(tf.i_sell) - tf.buy * value(tf.i_buy); // Pool gives `sell`, receives `buy`
        if (gain <= arb_cost_usd / usd_per_unit) {
            s = 0;
        }
    }
    if (s > 0) {
        step_dir = dir;
    }
    return s;
}
