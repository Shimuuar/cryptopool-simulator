// Tests of the trader models (arbitrageur.hpp).
#include "arbitrageur.hpp"
#include <gtest/gtest.h>
#include <cmath>
#include <stdexcept>
#include <vector>


TEST(ArbModel, LookEdges) {
    const std::vector<money> edges = {1, 2};
    const std::vector<money> v     = {10, 20, 30};
    EXPECT_EQ(ArbModel::look(edges, v, 0.5), 10);
    EXPECT_EQ(ArbModel::look(edges, v, 1.0), 10); // x <= edge stays in the cell
    EXPECT_EQ(ArbModel::look(edges, v, 1.5), 20);
    EXPECT_EQ(ArbModel::look(edges, v, 2.0), 20);
    EXPECT_EQ(ArbModel::look(edges, v, 3.0), 30);
}

TEST(ArbTwo, LargerTradeWins) {
    ArbTwo m;
    m.a_s = 1; m.cap = 100; m.a_l = 1; m.f = 0.6; m.on = true;
    EXPECT_EQ(m.share(50,   0, 0), 1);    // small closes the gap, beats f
    EXPECT_EQ(m.share(1000, 0, 0), (money)0.6); // small 0.1 < f
    EXPECT_EQ(m.share(1000, 0, 1), 0.1L); // large does not arrive
    m.a_s = 0.2;
    EXPECT_EQ(m.share(1000, 0.5, 1), 0);  // neither arrives
    m.present = 0;
    EXPECT_EQ(m.share(1000, 1, 0), 0);    // large absent
}

TEST(ArbProfit, HandComputed) {
    // e = 10 bp, N = $100k, kap = 30 bp at $100k, h = 0:
    // q* = N e / (e + k N) = 1e5 * 1e-3 / (1e-3 + 3e-3) = 25,000
    // pi = 25 - 3.125 - 9.375 = 12.5
    ArbProfit m;
    ArbProfitType t;
    t.kap  = 30;
    t.cbar = 12.5;             // G = pi / (pi + c) = 1/2
    t.nbar = 2 * logl(2.L);    // p = 1 - exp(-ln 2) = 1/2
    m.types = {t}; m.on = true;
    EXPECT_NEAR((double)m.share(0, 1e-3L, 1e5L, false, 0.0),    0.25, 1e-15);
    EXPECT_NEAR((double)m.share(0, 1e-3L, 1e5L, false, 0.4999), 0.25, 1e-15);
    EXPECT_EQ  (m.share(0, 1e-3L, 1e5L, false, 0.5001), 0);
    // Clip and hedge cost
    m.types[0].Q = 1e4;
    EXPECT_NEAR((double)m.share(0, 1e-3L, 1e5L, false, 0.0), 0.1, 1e-15);
    m.types[0].h = 1e-3;
    EXPECT_EQ(m.share(0, 1e-3L, 1e5L, false, 0.0), 0);
}


// A pool and an open gap: outside price above the pool's, AMM buys coin 0
struct GapFixture {
    ConstantProduct curve;
    FlatFee         fee{0.001, 0};
    FullAMMState    pool{AMMState(2000, Prices{1, 1}), curve};
    Trade           need{10, 0, 1, pool.amm, curve};
    ArbGap gap(u64 t) const { return ArbGap{t, 1.1, pool, need, curve, fee}; }
};

TEST(Arbitrageur, IdealByDefault) {
    GapFixture f;
    JSON j;
    Arbitrageur arb(j);
    arb.beginStep(0, f.pool.amm);
    EXPECT_EQ(arb.turns(), 1);
    EXPECT_EQ(arb.share(0, f.gap(0)), 1);
}

TEST(Arbitrageur, DrawsEveryStep) {
    // Same seed: the decision at step i doesn't depend on whether
    // earlier steps had a gap
    GapFixture f;
    JSON j;
    j["arb_two_type"]["small_arrival"]  = 0.5;
    j["arb_two_type"]["small_cap_usd"]  = 1e30;
    j["arb_two_type"]["large_arrival"]  = 0.0;
    j["arb_two_type"]["large_fraction"] = 0.5;
    j["arb_two_type"]["seed"]           = 7;
    Arbitrageur a(j), b(j);
    int trades = 0;
    for (u64 t = 0; t < 200; t++) {
        a.beginStep(t, f.pool.amm);
        b.beginStep(t, f.pool.amm);
        const money sa = a.share(0, f.gap(t));
        trades += sa > 0;
        if (t % 2 == 0) {
            EXPECT_EQ(sa, b.share(0, f.gap(t)));
        }
    }
    EXPECT_GT(trades, 50);
    EXPECT_LT(trades, 150);
}

TEST(Arbitrageur, ProfitTurns) {
    JSON j;
    j["arb_profit"]["types"][0]["nbar"]     = 0.086;
    j["arb_profit"]["types"][0]["cbar_usd"] = 2.7;
    j["arb_profit"]["types"][1]["nbar"]     = 0.62;
    j["arb_profit"]["types"][1]["cbar_usd"] = 17.6;
    Arbitrageur arb(j);
    EXPECT_EQ(arb.turns(), 2);
}

TEST(Arbitrageur, Schedule) {
    GapFixture f;
    JSON j;
    j["arb_fraction"] = 0.15;
    j["schedule"][0]["t"]            = 100;
    j["schedule"][0]["arb_fraction"] = 0.55;
    Arbitrageur arb(j);
    arb.beginStep(99, f.pool.amm);
    EXPECT_EQ(arb.share(0, f.gap(99)), (money)0.15);
    arb.beginStep(100, f.pool.amm);
    EXPECT_EQ(arb.share(0, f.gap(100)), (money)0.55);
}

TEST(Arbitrageur, ScheduleRejectsOtherKeys) {
    JSON j;
    j["schedule"][0]["t"]                  = 100;
    j["schedule"][0]["lp_profit_fraction"] = 0.5;
    EXPECT_THROW(Arbitrageur{j}, std::runtime_error);
}

TEST(Arbitrageur, CostAddOn) {
    // Need: 10 coin 0 in; out ~ 10 coin 1 less fee, worth ~ 11 at 1.1: gain ~ 1
    GapFixture f;
    {
        JSON j;
        j["arb_cost_usd"] = 0.5;
        Arbitrageur arb(j);
        arb.beginStep(0, f.pool.amm);
        EXPECT_EQ(arb.share(0, f.gap(0)), 1);
    }
    {
        JSON j;
        j["arb_cost_usd"] = 5.0;
        Arbitrageur arb(j);
        arb.beginStep(0, f.pool.amm);
        EXPECT_EQ(arb.share(0, f.gap(0)), 0);
    }
}
