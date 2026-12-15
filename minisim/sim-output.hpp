#pragma once
// Unitilites for writing results of simulation
#include "simulation.hpp"
#include <memory>


// Interface for generating detailed output
class SimOuput {
public:
    SimOuput(int skip);
    virtual ~SimOuput();
    // Record single simulation point
    virtual void recordPoint(
        u64 t,
        const FullAMMState& initial_state,
        const FullAMMState& state,
        PriceOracle::State& oracle,
        money xcp_profit,
        money local_boost_rate
        ) = 0;
protected:
    // Return True if data point should be skipped
    bool checkSkip();
private:
    int m_skip;
    int m_skip_counter;
};


// Write output into JSON file
std::unique_ptr<SimOuput> makeOutputJSON(const std::string& path, int skip=1);

// Write output into Apache Parquet file
std::unique_ptr<SimOuput> makeOutputParquet(const std::string& path, int skip=1);
