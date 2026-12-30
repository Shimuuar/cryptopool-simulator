#pragma once
// Trader models for the arbitrageur.
//
// The simulation finds the trade that closes the gap between the pool
// and the outside price (the "need" N: up to the edge of the fee band,
// capped by outside volume). A model here only decides which share of
// N is traded at this step: 1 is the ideal arbitrageur, 0 is no trade.
//
// Keys of a configuration:
//
//   (none)           ideal: trade all of N
//   arb_fraction     constant share k of N; also multiplies the table share
//   arb_model        {arrival: {excess_bp, prob}, packet: {need, fraction}, seed}
//                    trade with a probability read by excess, a share read by N in dollars
//   arb_two_type     {small_arrival, small_cap_usd, large_arrival, large_fraction,
//                     large_present, seed}
//   arb_profit       {types: [{nbar, cbar_usd, rho, h_bp, kap, clip_usd, present}, ...], seed}
//                    types act in turn, in list order, each on the pool the previous one left
//   arb_cost_usd     add-on: skip a trade whose gain at the outside price is not above this
//   usd_per_unit     real dollars per simulated unit of coin 0 (default 1)
//   real_pool_value  real pool value in dollars; usd_per_unit then follows the pool each step
//   schedule         [{t, <any key above>, arb_large_present}, ...] in ascending t,
//                    applied at the first step with time >= t
//
// Models with a probability draw their random numbers at every step,
// gap or not, so runs with the same seed use the same draw at the same
// time.
#include "simulation.hpp"

#include <random>
#include <vector>


// One open gap, as the arbitrageur sees it.
struct ArbGap {
    u64                 t;
    money               ext_price; // Outside price, coin 0 per coin 1
    const FullAMMState& pool;      // Pool before the trade
    const Trade&        need;      // On-curve trade to the band edge, volume capped, before fee
    const Curve&        curve;
    const Fee&          fee;
};

// Arrival table by excess (bp) and share table by need (dollars).
// Value k applies while x <= edges[k]; the last one above the last edge.
struct ArbModel {
    bool on = false;
    std::vector<money> e_edges, e_prob, n_edges, n_frac;

    void read(const JSON::ref& j);
    money share(money excess_bp, money need_usd, money u) const;
    static money look(const std::vector<money>& edges, const std::vector<money>& v, money x);
};

// Small trader: arrives with a_s, trades up to cap dollars. Large trader:
// arrives with a_l * present, trades the share f. Both: the larger trade.
struct ArbTwo {
    bool  on = false;
    money a_s = 0, cap = 0, a_l = 0, f = 1, present = 1;

    void read(const JSON::ref& j);
    money share(money need_usd, money u_small, money u_large) const;
};

// Profit-responding trader type, see ArbProfit::share.
struct ArbProfitType {
    money nbar    = 0;      // Expected number of traders who notice the gap
    money cbar    = 1;      // Median fixed cost per transaction, dollars
    money rho     = 0;      // Extra arrival after a trade in the same direction
    money h       = 0;      // Hedge cost per dollar (fraction)
    money kap     = 0;      // Marginal hedge cost in bp at $100k
    money Q       = 1e30L;  // Inventory clip, dollars
    money present = 1;      // 0..1
};

struct ArbProfit {
    bool on = false;
    std::vector<ArbProfitType> types;

    void read(const JSON::ref& j);
    // Share of the need traded by type k (0 = does not arrive). e is the
    // excess as a fraction, u the type's draw for this step.
    money share(size_t k, money e, money need_usd, bool prev, money u) const;
};


class Arbitrageur {
public:
    // Reads the arb_* keys of a configuration. Without them: ideal.
    explicit Arbitrageur(const JSON& jconf);

    // Number of turns in one step: trader types acting one after another.
    int   turns() const;
    // Call once per step before the arbitrage: schedule, dollar
    // conversion, this step's random draws.
    void  beginStep(u64 t, const AMMState& amm);
    // Share of gap.need to trade in this turn; 0 = no trade.
    money share(int turn, const ArbGap& gap);

private:
    struct ScheduleEntry {
        u64       t = 0;
        bool      has_fraction = false; money fraction = 1;
        ArbModel  model;
        ArbTwo    two;
        ArbProfit profit;
        bool      has_present  = false; money present  = 1;
        bool      has_upu      = false; money upu      = 1;
        bool      has_rpv      = false; money rpv      = 0;
    };
    void apply(const ScheduleEntry& e);
    void check() const;

    money     arb_fraction    = 1;
    ArbModel  arb_model;
    ArbTwo    arb_two;
    ArbProfit arb_profit;
    money     arb_cost_usd    = 0;
    money     usd_per_unit    = 1;
    money     real_pool_value = 0;

    std::vector<ScheduleEntry> schedule;
    size_t                     next_sched = 0;

    std::mt19937_64    rng;
    money              u_table = 0, u_small = 0, u_large = 0; // This step's draws
    std::vector<money> u_types;
    int                prev_dir = 0; // Direction of the last trade in the previous step: +1, -1 or 0
    int                step_dir = 0; // Same for this step
};
