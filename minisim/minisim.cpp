#include "simulation.hpp"
#include "sim-threading.hpp"
#include "sim-data.hpp"
#include "sim-json.hpp"
#include "sim-output.hpp"
#include "arbitrageur.hpp"

#include <getopt.h>
#include <iostream>
#include <sstream>
#include <cassert>
#include <cstdio>
#include <string>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <stdexcept>
#include <cmath>

using std::vector, std::string, std::min, std::max;


static inline money mabs(money val) noexcept {
    return val >= 0 ? val : -val;
}

std::unique_ptr<TradeDataArray> get_all(const JSON &jin, int last_elems) {
    if( jin["datafile"].size() != 1 ) {
        std::cerr << "Minisim: only 2-coin pools are supported\n";
        exit(1);
    }
    JSON::ref data = jin["datafile"][0];
    // Legacy convention
    if( data.is_string() ) {
        std::string name = "download/" + static_cast<std::string>(data) + ".json";
        printf("using Binance JSON file '%s'\n", name.c_str());
        return make_binance_data(name, last_elems);
    }
    // New conventions
    std::string source = data["source"];
    if( source == "binance" ) {
        std::string name = data["file"];
        printf("using Binance JSON file '%s'\n", name.c_str());
        return make_binance_data(name, last_elems);
        //----
    } else if( source == "mmap" ) {
        std::string name = data["file"];
        printf("using mmaped data '%s'\n", name.c_str());
        return make_mmaped_data(name);
        //----
    } else if( source == "time_series" ) {
        std::string name = data["file"];
        printf("using Binance JSON file '%s'\n", name.c_str());
        return make_time_series(name);
    }
    throw std::runtime_error("Unknow data source");
}



struct extra_data {
    money APY = 0;
    money APY_boost = 0;
    money APR_geo_mean = 0;
    money liq_density = 0;
    money slippage = 0;
    money volume = 0;
    money imbalance = 0;
    money imbalance_integral = 0;
};

struct Trader {
    Trader(const JSON &jconf, const Prices &p0) :
        ext_fee(jconf["ext_fee"]),
        gas_fee(jconf["gas_fee"]),
        curve(    Curve::make(jconf["curve"])),
        fee_model(Fee::  make(jconf["fee"])),
        state0(jconf["D"], p0),
        arb(jconf)
    {
        if( !curve ) {
            throw std::runtime_error("Failed to initialize curve");
        }
        if( !fee_model ) {
            throw std::runtime_error("Failed to initialize fee model");
        }
        price_oracle.ma_half_time = jconf["ma_half_time"];
        //--
        money D = jconf["D"];
        adjustment_step = jconf["adjustment_step"];
        allowed_extra_profit = jconf["allowed_extra_profit"];

        if (jconf.contains("lp_profit_fraction"))
            this->lp_profit_fraction = jconf["lp_profit_fraction"];
        else
            this->lp_profit_fraction = 0.5L;

        log = jconf["log"];
        this->dx = D * 1e-8L;
        this->not_adjusted = false;
    }

    void tweak_price_2(const FullAMMState& initial_state,
                       const FullAMMState& oldstate,
                       FullAMMState& state,
                       money xcp_profit,
                       u64 t,
                       money spot_prev,
                       PriceOracle::State &oracle);

    void simulate(const TradeDataArray*test_data, extra_data *extdata, std::unique_ptr<SimOuput> output);

    PriceOracle price_oracle;
    money dx;
    money adjustment_step;
    money allowed_extra_profit;
    int log;
    const money ext_fee;
    const money gas_fee;
    money lp_profit_fraction;
    bool not_adjusted;
    std::unique_ptr<Curve> curve;
    std::unique_ptr<Fee>   fee_model;
    AMMState state0;
    Arbitrageur arb;
};


// Aggregation of boost integral
struct AggBoostIntegral {
    void aggBoostIntegral(money boost) {
        boost_integral *= boost;
    }
    money boost_integral = 1.0;
};

// Aggregation of slippage data
struct AggSlippage {
    void aggSlippage(const money               dt,
                     const FullAMMState&       state_before,
                     const FullAMMState&       state_after,
                     const Trade&              trade,
                     const PriceOracle::State& oracle);

    money slippage_count = 0.0;
    money antislippage   = 0.0;
    money slippage       = 0.0;
    money volume         = 0.0;
    money total_vol      = 0.0;
};

void AggSlippage::aggSlippage(const money               dt,
                              const FullAMMState&       state_before,
                              const FullAMMState&       state_after,
                              const Trade&              trade,
                              const PriceOracle::State& oracle)
{
    const int a = 0;
    const int b = 1;
    const money trade_dx = trade.amountFor(a);
    const money trade_dy = trade.amountFor(b);
    const money p_before = state_before.price;
    const money p_after  = state_after.price;
    total_vol += trade_dx * oracle.price[a];
    volume    += trade_dy
               / (state_after.amm.xs[b] + state_after.amm.xs[a] / p_after);
    const money _slippage = (trade_dy * (p_before + p_after))
                          / (2.L * (mabs(p_before - p_after)) * state_after.amm.xs[b]);
    // Slippage
    if (_slippage > 1e-10) {
        slippage_count += dt;
        antislippage   += dt * _slippage;
        slippage       += dt / _slippage;
        // FIXME: cannot compute imbalance. Formula below is curve specific
        // imbalance      += mabs(logl(last / state_trade.amm.price[1])) * curve->A * last_time;
    }
}

struct AggImbalance {
    void aggImbalance(money dt, const AMMState& state);

    money imbalance_integral = 0.0;
};

void AggImbalance::aggImbalance(money dt, const AMMState& state) {
    TokensXP _xp(state);
    money bal_mul = (_xp[0] + _xp[1]);
    bal_mul = 4 * _xp[0] * _xp[1] / (bal_mul * bal_mul);
    imbalance_integral += (1.L - bal_mul) * dt;
}

struct Aggregator :
    public AggBoostIntegral,
    public AggSlippage,
    public AggImbalance
{};

void Trader::simulate(const TradeDataArray *test_data,
                      extra_data *extdata,
                      std::unique_ptr<SimOuput> output
    )
{
    const size_t total_elements = test_data->size();
    const price_point* mapped_data = test_data->array();
    money xcp_profit = 1.0L;
    money imbalance = 0;
    FullAMMState state(state0, *curve);
    const FullAMMState initial_state = state;
    money last_prices = state.price;
    money APY = 0.0;
    money APY_boost = 0.0;
    Aggregator agg;

    assert(total_elements > 0 );
    //
    constexpr int a = 0;
    constexpr int b = 1;
    const u64   start_t               = mapped_data[0].t;
    long double last_time_tweak_price = mapped_data[0].t;
    PriceOracle::State oracle = price_oracle.init(start_t, state0.price);
    money last                = oracle.price[b] / oracle.price[a];
    //
    for (size_t i = 0; i < total_elements; i++) {
        long double last_time = 0;
        price_point d = mapped_data[i];
        if( i > 0 ) {
            last_time = d.t - mapped_data[i-1].t;
        }

        auto apply_tweak_trade = [&](const FullAMMState& oldst, FullAMMState& st) {
            money ps_before = st.amm.price[1];
            money cur_get_p = curve->computeP(st.amm);
            tweak_price_2(initial_state, oldst, st, xcp_profit, d.t, last_prices, oracle);
            last_prices = cur_get_p * ps_before;
            last_time_tweak_price = d.t;
        };

        // Attempt to make arbitrage trade
        arb.beginStep(d.t, state.amm);
        for (int turn = 0; turn < arb.turns(); turn++) {
            AMMState st_after; // State after on-curve trade 
            bool arb_trade = curve->computeStateForPriceFee(state.amm, d.price, *fee_model, st_after, ext_fee);
            if( arb_trade ) {
                Trade trade(state.amm, st_after);
                // Check that we aren't volume limited.
                const money ext_vol = money(d.volume * oracle.price[b]); //  <- now all is in USD
                if( trade.amountFor(0) > ext_vol ) {
                    if( d.price > state.price ) {
                        // Buy X, sell Y
                        trade = Trade(ext_vol, 0, 1, state.amm, *curve);
                    } else {
                        // Buy Y, sell X
                        trade = Trade(d.volume, 1, 0, state.amm, *curve);
                    }
                }
                // Trader model: share of the need actually traded (1 = ideal arbitrageur)
                const money share = arb.share(turn, ArbGap{d.t, d.price, state, trade, *curve, *fee_model});
                if( share <= 0 ) continue;
                if( share < 1 ) trade = Trade(share * trade.buy, trade.i_buy, trade.i_sell, state.amm, *curve);
                Trade        trade_fee   = trade.applyFee(fee_model->computeTradeFee(state.amm, trade));
                FullAMMState state_trade = FullAMMState(state, trade_fee, *curve);
                xcp_profit += (state_trade.xcp - state.xcp) / initial_state.xcp;
                // Update volume & slippage statistics
                agg.aggSlippage(last_time, state, state_trade, trade, oracle);
                // Apply correction to a price scale
                FullAMMState state_price = state_trade;
                apply_tweak_trade(state_trade, state_price);
                last  = state_trade.price;
                state = state_price;
            }
        }

        // Boost with special donations to the pool
        money local_boost_rate = fee_model->localBoostRate(state.amm);
        if (local_boost_rate > 0) {
            money _boost = (1.L + last_time * local_boost_rate);
            state.amm.xs[0] = state.amm.xs[0] * _boost;
            state.amm.xs[1] = state.amm.xs[1] * _boost;
            state.compute(*curve);
            agg.aggBoostIntegral(_boost);
        }

        // only tweak_price every N seconds or on trade
        if (d.t - last_time_tweak_price >= 3600) {
            FullAMMState state_ = state; // FIXME: Work duplication!
            apply_tweak_trade(state_, state);
        }

        agg.aggImbalance(last_time, state.amm);

        money ideal_vp = 1 + (xcp_profit - 1) * lp_profit_fraction;
        money ARU_y    = (86400.L * 365.L / (d.t - start_t + 1.L));
        APY            = powl(ideal_vp,                      ARU_y) - 1.L;
        APY_boost      = powl(ideal_vp / agg.boost_integral, ARU_y) - 1.L;

        if (i % 1024 == 0 && log) {
            money xcp_profit_real = state.xcp / initial_state.xcp;
            printf("t=%lu %.1Lf%%\ttrades: 0\tAMM: %.5Lf\tTarget: %.5Lf\tVol: %.4Lf\tPR:%.2Lf\txCP-growth: {%.10Lf}\tAPY:%.1Lf%%\ttw_apr:0.0%%\tfee:%.3Lf%% .\n",
                   d.t,
                   100.L * i / total_elements,
                   last,
                   state.amm.price.p[1],
                   agg.total_vol,
                   (xcp_profit_real - 1.) / (xcp_profit - 1.L),
                   xcp_profit_real,
                   APY * 100.L,
                   fee_model->computeFee(state.amm) * 100.L);
        }

        if (output) {
            output->recordPoint(d.t, initial_state, state, oracle, xcp_profit, local_boost_rate);
        }

        if (agg.slippage > 1e20 and agg.slippage_count > 0) {
            printf("*** Slippage is too high %.5Lf\n", agg.slippage);
        }
    }
    extdata->imbalance_integral = agg.imbalance_integral / (oracle.time - start_t + 1.L);
    extdata->slippage = agg.slippage / agg.slippage_count / 2.L;
    extdata->imbalance = imbalance / agg.slippage_count / 2.L;
    extdata->liq_density = 2.L * agg.antislippage / agg.slippage_count;
    extdata->APY = APY;
    extdata->volume = agg.volume;
    extdata->APY_boost = APY_boost;
    extdata->APR_geo_mean = 0;
}

void Trader::tweak_price_2(const FullAMMState& initial_state,
                           const FullAMMState& oldstate,
                           FullAMMState& state,
                           money xcp_profit,
                           u64 t,
                           money spot_prev,
                           PriceOracle::State &oracle
    )
{
    const int N = 2;

    // --- Feed the EMA with the pool's own spot (pre-fee marginal price),
    //     coin0 per coin1, computed at the current state.
    const money amm_p01 = spot_prev;             // dx/dy (coin0 per coin1)
    // money amm_p01 = price_2(0, 1);
    // Optional: cap like the real pool (avoid extreme oracle jumps)
    const money capped_p01 = std::min(amm_p01, 2.L * state.amm.price[1]);

    const Prices spot = {1.L, capped_p01};    
    oracle.record(t, spot);


    // # price_oracle looks like [1, p1, p2, ...] normalized to 1e18
    money S = 0;
    for (size_t i = 0; i < N; i++) {
        auto t = oracle.price[i] / state.amm.price[i] - 1.L;
        S += t*t;
    }
    const money norm = sqrt(S);
    const money _adjustment_step = min(adjustment_step, norm / 5);
    if (norm <= _adjustment_step) {
        // Already close to the target price
        return;
    }

    {
        money xcp_profit_real = state.xcp / initial_state.xcp;
        if (not not_adjusted and (xcp_profit_real > xcp_profit * lp_profit_fraction + (1.L - lp_profit_fraction) + allowed_extra_profit)) {
            not_adjusted = true;
        }
        if (not not_adjusted) {
            return;
        }
    }

    FullAMMState old_state = state;
    {
        auto p_target = state.amm.price.p[1];
        auto p_real   = oracle.price[1];
        state.amm.price.p[1] = p_target + _adjustment_step * (p_real - p_target) / norm;
    }
    state.compute(*curve);

    {
        money xcp_profit_real = state.xcp / initial_state.xcp;
        if (xcp_profit_real <= xcp_profit * lp_profit_fraction + (1.L - lp_profit_fraction)) {
            //  If real profit is less than equilibrium - revert params back
            state = old_state;
            not_adjusted = false;
        }
    }
}


class SimulationTask : public Workload {
public:
    SimulationTask(JSON *_result) :
        result(_result)
    {}
    int                       num = 0;
    JSON                      jconf;
    const TradeDataArray     *test_data = nullptr;
    std::unique_ptr<SimOuput> output;
    extra_data                extra_result;
    JSON                     *result;

    virtual void work();
    virtual void fini();

    virtual ~SimulationTask() = default;
private:
};

void SimulationTask::work() {
    int tid = 0;
    printf("[%d]: pick up configuration %d\n", tid, num);
    Trader trader(jconf, test_data->initialPriceScale());
    auto start_simulation = get_thread_time();
    printf("Configuration %d: begin simulation\n", num);
    trader.simulate(test_data, &extra_result, std::move(output));
    printf("Liquidity density vs that of xyz=k: %Lf\n", extra_result.liq_density);
    printf("APY-boost: %Lf%%\n", extra_result.APY_boost * 100.L);
    printf("APR-geo-mean: %Lf%%\n", extra_result.APR_geo_mean * 100.L);
    printf("APY: %Lf%%\n", extra_result.APY * 100.L);
    auto end = get_thread_time();
    print_clock("Total simulation time", start_simulation, end);
}

void SimulationTask::fini() {
    JSON::ref dst = (*result)["configuration"][num]["Result"];
    dst["APY"]                = extra_result.APY;
    dst["liq_density"]        = extra_result.liq_density;
    dst["slippage"]           = extra_result.slippage;
    dst["imbalance"]          = extra_result.imbalance;
    dst["volume"]             = extra_result.volume;
    dst["APY_boost"]          = extra_result.APY_boost;
    dst["APR_geo_mean"]       = extra_result.APR_geo_mean;
    dst["imbalance_integral"] = extra_result.imbalance_integral;
}


static void usage(std::ostream& out) {
    out << "Usage: foo [options] <job.json>\n"
        << "  --threads N         run using number of threads (default: 1)\n"
        << "  --trim N            use only N last elements in time series\n"
        << "  -r, --result FILE   write summary results into FILE\n"
        << "  --out-json   FILE   write detailed JSON output into FILE (w.out extension)\n"
#ifdef SUPPORT_PARQUET
        << "  --out-parquet FILE  write detailed Parquet output into FILE (w.out extension)\n"
#endif
        << "  --out-skip N        write only every Nth point (default=1)\n"
        ;
}

int main(int argc, char **argv) {
    int param_threads = 1;
    int param_trim    = 0;
    std::string job_file;
    std::string result_file;
    std::string out_json;
    std::string out_parquet;
    int out_skip = -1;
    // Parse command line arguments using getopt
    {
        static const option long_opts[] = {
            {"threads",     required_argument, nullptr, 't'},
            {"trim",        required_argument, nullptr, 1001},
            {"out-json",    required_argument, nullptr, 1002},
            {"out-parquet", required_argument, nullptr, 1003},
            {"out-skip",    required_argument, nullptr, 1004},
            {"result",      required_argument, nullptr, 'r'},
            {"help",        no_argument,       nullptr, 'h'},
            {nullptr, 0, nullptr, 0}
        };
        while(true) {
            int opt = getopt_long(argc, argv, "t:r:h", long_opts, nullptr);
            if( opt == -1 ) { break; }
            switch (opt) {
            case 't':
                param_threads = std::stoi(optarg);
                break;
            case 1001:
                param_trim = std::stoi(optarg);
                break;
            case 1002:
                out_json = optarg;
                break;
            case 1003:
                out_parquet = optarg;
                break;
            case 1004:
                out_skip = std::stoi(optarg);
                break;
            case 'r':
                result_file = optarg;
                break;
            case 'h':
                usage(std::cout);
                return 0;
            default:
                return 1;
            }
        }
        if (optind >= argc) {
            std::cerr << "Error: missing mandatory positional argument\n";
            return 1;
        } else if (optind + 1 < argc) {
            std::cerr << "Error: too many positional arguments\n";
            return 1;
        }
        job_file = argv[optind];
    }
    if( out_json.length() > 0 && out_parquet.length() > 0 ) {
        std::cerr << "Error: only one detailed output format can be selected\n";
        return 1;
    }
    // Run simultion 
    try {
        double real_time_start = get_total_time();
        JSON jin;
        jin.load_file(job_file);
        int configurations = jin["configuration"].size();
        if (configurations <= 0) {
            printf("No configurations found\n");
            return 0;
        }
        printf("Total %d configurations will be processed in %d threads\n", configurations, param_threads);
        std::unique_ptr<TradeDataArray> test_data = get_all(jin, param_trim);
        double time_start      = get_total_time();
        double wall_time_start = get_wall_time();
        WorkQueue work_queue(param_threads);
        JSON result = jin;
        // Read out_skip from configuration if not specified on command line
        if( out_skip == -1 ) {
            if( jin.contains("out_skip") ) {
                out_skip = jin["out_skip"];
            } else {
                out_skip = 1;
            }
        }
        //
        for (int i = 0; i < configurations; i++) {
            std::unique_ptr<SimulationTask> task = std::make_unique<SimulationTask>(&result);
            task->num       = i;
            task->test_data = &*test_data;
            task->jconf     = jin["configuration"][i];
            if( out_json.length() > 0 ) {
                std::ostringstream ss;
                ss << out_json << i << ".json";
                task->output = makeOutputJSON(ss.str(), out_skip);
            }
            if( out_parquet.length() > 0 ) {
                std::ostringstream ss;
                ss << out_parquet << i << ".parquet";
                task->output = makeOutputParquet(ss.str(), out_skip);
            }
            work_queue.enqueue(std::move(task));
        }
        work_queue.start();
        work_queue.join();

        if( result_file.size() > 0 ) {
            result.save_file(result_file);
        }
        double time_end = get_total_time();
        double wall_time_end = get_wall_time();
        print_clock("Data reading and preprocessing time", real_time_start, time_start);
        print_clock("Total simulation wall time", wall_time_start, wall_time_end);
        print_clock("Total simulation processor time", time_start, time_end);
        printf("Parallelizm ratio %.5lf\n", (time_end - time_start) / (wall_time_end - wall_time_start));
    }
    catch ( const std::exception &e ) {
        std::cerr << "Error:   " << e.what()         << std::endl;
        std::cerr << "Of type: " << typeid(e).name() << std::endl;
        return 1;
    }
    return 0;
}
