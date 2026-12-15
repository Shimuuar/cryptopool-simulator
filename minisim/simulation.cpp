
#include "simulation.hpp"
#include <stdexcept>
#include <cmath>
#include <map>
#include <iostream>


TokensXP::TokensXP(const Tokens& xs, const Prices& price) {
    for (int i = 0; i < 2; i++) {
        this->x[i] = xs[i] * price[i];
        assert(xs[i] > 0);
    }
}

TokensXP::TokensXP(const AMMState& st) :
    TokensXP(st.xs, st.price)
{}

static inline money mabs(money val) noexcept {
    return val >= 0 ? val : -val;
}

bool Curve::computeXPforPFee(const AMMState& st0, money P, const Fee& fee_model, TokensXP& xp, money ext_fee) const {
    auto converged = [&](money P_marg) {
        return mabs(P_marg - P) / P < 1e-9;
    };
    // Fee and price at initial point
    money    P0  = computeP(st0);
    AMMState st  = st0;
    money    fee = fee_model.computeFee(st) + ext_fee;
    if( P >= P0 / (1 - fee) ) {
        for(int i = 0; i < 255; i++ ) {
            computeXPforP(st, P * (1 - fee), xp);
            st.xs[0]     = xp[0] / st.price[0];
            st.xs[1]     = xp[1] / st.price[1];
            fee          = fee_model.computeFee(st) + ext_fee;
            money P_AMM  = computeP(st);
            money P_marg = P_AMM / (1 - fee);
            if( converged(P_marg) ) {
                return true;
            }
        }
        throw std::runtime_error("computeXPforPFee: convergence failed");
    } else if ( P <= P0*(1 - fee) ) {
        for(int i = 0; i < 20; i++ ) {
            computeXPforP(st, P / (1 - fee), xp);
            st.xs[0]     = xp[0] / st.price[0];
            st.xs[1]     = xp[1] / st.price[1];
            fee          = fee_model.computeFee(st) + ext_fee;
            money P_AMM  = computeP(st);
            money P_marg = P_AMM * (1 - fee);
            if( converged(P_marg) ) {
                return true;
            }
        }
        std::cerr << st0 << std::endl;
        std::cerr << "P = " << P << std::endl;
        throw std::runtime_error("computeXPforPFee: convergence failed");
    }
    return false;
}


void Curve::computeStateForPrice(const AMMState& st0, money P, AMMState& st) const {
    TokensXP xp;
    computeXPforP(st0, P / st0.price[1], xp);
    st.price = st0.price;
    st.xs[0] = xp[0] / st0.price[0];
    st.xs[1] = xp[1] / st0.price[1];
}

bool Curve::computeStateForPriceFee(const AMMState& st0, money P, const Fee& fee, AMMState& st, money ext_fee) const {
    TokensXP xp;
    if( computeXPforPFee(st0, P / st0.price[1], fee, xp, ext_fee) ) {
        st.price = st0.price;
        st.xs[0] = xp[0] / st0.price[0];
        st.xs[1] = xp[1] / st0.price[1];
        return true;
    } else {
        return false;
    }
}


// ----------------------------------------------------------------
// -- Curve
// ----------------------------------------------------------------

static money geometric_mean_2(money const *x) {
    return sqrtl(x[0] * x[1]);
}
static money geometric_mean_2(const TokensXP &x) {
    return sqrtl(x[0] * x[1]);
}


static money newton_D_2(money A, const TokensXP &xx, money D0) {
    // ***
    // This now uses stableswap invariant (because invariants are pluggable)
    // ***
    money S = 0;
    const size_t N = 2;
    money x[2];
    for (size_t i = 0; i < N; i++) {
        S += x[i] = xx[i];
    }
    money D = D0;
    A *= N;  // A is already A * N**(N-1)

    for (int i=0; i < 255; i++) {
        money D_P = D;
        for (auto const &_x: x) {
            D_P = D_P * D / (N * _x);
        }
        money Dprev = D;
        D = (A * S + D_P * N) * D / ((A - 1) * D + (N + 1) * D_P);
        if (mabs(D - Dprev) <= 1e-6) {
            return D;
        }
    }
    return D; // we ignore convergence error in simulation
    throw std::logic_error("Newton_D: did not converge");
}

static money newton_y(money A, const TokensXP& x, money D, int i) {
    const money y = x[1-i] / D;
    //
    const money b  = A / (2*y);
    const money Ay = A*y - A + 0.5;
    return D * b / (sqrtl(Ay*Ay + b) + Ay) / 2 / A;
}

static money get_p_2(const TokensXP& x, money D, money A) {
    money ANN = A * 2.;
    money Dr = D / 4.;
    for (size_t idx = 0; idx < 2; ++idx) {
        Dr = Dr * D / x[idx];
    }
    money xp0_A = ANN * x[0];
    return
        (xp0_A + Dr * x[0] / x[1]) / (xp0_A + Dr);
}

static money solve_D(money A, const TokensXP &x) {
    auto D0 = 2 * geometric_mean_2(x); //  # <- fuzz to make sure it's ok XXX
    return newton_D_2(A, x, D0);
}


Stableswap::Stableswap(money _A) :
    A(_A)
{}
Stableswap::Stableswap(const JSON::ref& json)
{
    if( json.contains("A") ) {
        A = json["A"];
    } else if( json.contains("a") ) {
        A = json["a"];
    } else {
        throw std::runtime_error("Missing A parameter for Stableswap curve");
    }
}
static Factory<Curve>::Register<Stableswap> reg_stableswap("stableswap");

money Stableswap::computeD(const AMMState& st) const {
    TokensXP xp(st);
    auto ret = solve_D(A, xp);
    return ret;
}

money Stableswap::computeY(const AMMState& st, money x, int i, int j) const {
    TokensXP xp(st);
    xp[i] = x * st.price[i];
    auto yp = newton_y(A, xp, computeD(st), j);
    auto ret = yp / st.price[j];
    return ret;
}

void Stableswap::computeXPforP(const AMMState& st, const money P, TokensXP& xp) const {
    const money D = computeD(st);
    // We solve equation for X using Newton's method and we pick state
    // `st' as initial approximation. It certainly have correct
    // invariant.
    //
    // We also must bracket root otherwise Newton step may drive us
    // into negative x.
    money x_low = 0;
    money x_hi  = 1.0 / 0.0;
    auto update_bracket = [&](money dP){
        if( dP > 0 ) {
            x_hi = xp.x[0];
        } else {
            x_low = xp.x[0];
        }
    };
    // Initial approximation
    xp = TokensXP(st);
    money dP = get_p_2(xp, D, A) - P;
    update_bracket(dP);
    for(int i = 0; i < 100; i++) {
        // Computation of dP/dx is done symboliclly using sympy in
        // stableswap.py
        //
        // Sadly sympy is not very good at CSE with powers
        money dP_dx;
        const money x = xp.x[0];
        const money y = xp.x[1];
        {
            const money x0 = y*y;
            const money x3 = x*x;
            const money D3 = D*D*D;
            const money x5 = 64*(A*A);
            const money x1 = 8*A;
            const money x2 = x*x0*x1;
            const money x4 = x1*x3*y;
            dP_dx = 2*D3*1.0/y*(D3*x2 + D3*x4 + x0*x5*(x*x*x*x) + x3*x5*(y*y*y*y) - x5*x*x*x*y*y*y + D3*D3)/((D3 + x2)*pow(D3 + x4, 2));
        }
        // Compute new estimate for X and revert to bisection if
        // Newton step bings us out of bracket
        xp.x[0] = x - dP / dP_dx;
        if( xp.x[0] < x_low ) {
            xp.x[0] = (x + x_low) / 2;
        } else if( xp.x[0] > x_hi ) {
            xp.x[0] = (x + x_hi) / 2;
        }
        // And Y
        xp.x[1] = newton_y(A, xp, D, 1);
        if( mabs( xp.x[0] - x ) / x < 1e-9 ) {
            return;
        }
        // Convergence is not reached compute new dP
        dP = get_p_2(xp, D, A) - P;
        update_bracket(dP);
    }
    throw std::runtime_error("Convergence failed");
}

money Stableswap::computeP(const AMMState& st) const {
    TokensXP xp(st);
    auto p = get_p_2(xp, computeD(st), this->A);
    return p;
}

money Stableswap::computeXcp(const AMMState& st) const {
    // First calculate the ideal balance
    //  Then calculate, what the constant-product would be
    auto D = computeD(st);
    money X[2];
    for (size_t i = 0; i < 2; i++) {
        X[i] = D  / (2 * st.price[i]);
    }
    return geometric_mean_2(X);
}



// ----------------------------------------------------------------
// -- Curve: constant product
// ----------------------------------------------------------------

ConstantProduct::ConstantProduct() = default;
ConstantProduct::ConstantProduct(const JSON::ref& json) {}
static Factory<Curve>::Register<ConstantProduct> reg_constant_product("constant_product");

money ConstantProduct::computeY(const AMMState& st, money x, int i, int j) const {
    const money inv = st.xs[0] * st.xs[1];
    return inv / x;
}

void ConstantProduct::computeXPforP(const AMMState& st, money P, TokensXP& x) const {
    TokensXP x0(st);
    money D     = sqrtl(x0[0] * x0[1]); // Not quite invariant
    money sqrtP = sqrtl(P);
    x[0] = D * sqrtP;
    x[1] = D / sqrtP;
}

money ConstantProduct::computeP(const AMMState& st) const {
    return st.xs[0] / st.xs[1] / st.price[1];
}

money ConstantProduct::computeXcp(const AMMState& st) const {
    return sqrtl(4 * st.xs[0] * st.xs[1]) / 2;
}
money ConstantProduct::computeD(const AMMState& st) const {
    return sqrtl(4 * st.xs[0] * st.xs[1]);
}


// ----------------------------------------------------------------
// -- Curve: concentrated CP
// ----------------------------------------------------------------

ConcentratedCP::ConcentratedCP(money _A) :
    A(_A)
{
    if( !(A > 0 && A <= 1) )
        throw std::runtime_error("Invalid A value");
}
ConcentratedCP::ConcentratedCP(const JSON::ref& json)
{
    if( json.contains("A") ) {
        A = json["A"];
    } else if( json.contains("a") ) {
        A = json["a"];
    } else {
        throw std::runtime_error("Missing A parameter for concentrated CP curve");
    }
    if( !(A > 0 && A <= 1) )
        throw std::runtime_error("Invalid A value");
}
static Factory<Curve>::Register<ConcentratedCP> reg_concentrated_cp("concentrated_cp");


static money get_p_concentrated_cp(const TokensXP& xp, money D, money A) {
    const money x = xp[0] / D;
    const money y = xp[1] / D;
    // Generated by sympy
    const money A2 = A*A;
    const money x_y = x + y;
    const money xy = x*y;
    const money x_y2 = x_y*x_y;
    const money P
        = (-A2*(2*x + 2*y) + 4*x*(2*A2 - 1) - 4*x*(4*A2*xy - x_y2) - 4*xy*(4*A2*x - 2*x - 2*y))
        / (-A2*(2*x + 2*y) - 4*xy*(4*A2*y - 2*x - 2*y) + 4*y*(2*A2 - 1) - 4*y*(4*A2*xy - x_y2));
    return P;
}

static money concentratedCP_solve_y(money A, const TokensXP& xp, money D, int i, int j) {
    money x = xp.x[i] / D;
    // Initial approximation for y
    money y = 0.25 / x;
    for (int i=0; i < 255; i++) {
        // Code generated by sympy
        const money A2   = A*A;
        const money x_y  = x + y;
        const money xy   = x*y;
        const money x_y2 = x_y*x_y;
        const money dy
            = (-A2*x_y2 + 4*xy*(2*A2 - 1) - 4*xy*(4*A2*xy - x_y2))
            / (2*A2*x_y - 4*x*(2*A2 - 1) + 4*x*(4*A2*xy - x_y2) - 8*xy*(-2*A2*x + x_y));
        // ----
        if( mabs(dy) / y < 1e-12 ) {
            return (y + dy) * D;
        }
        y += dy;
    }
    throw std::logic_error("ConcentratedCP::computeY: did not converge");    
}

static money concentratedCP_solve_D(money A, TokensXP& xp) {
    money x  = xp[0];
    money y  = xp[1];
    // Code generated using sympy
    const money A2   = A*A;
    const money x_y  = x + y;
    const money xy   = x*y;
    const money x_y2 = x_y*x_y;
    const money D2   = 4*xy*(-4*A2*xy + x_y2)/(A2*x_y2 - 8*A2*xy + 4*xy);
    // ----
    assert(D2 > 0);
    return sqrtl(D2);
}

money ConcentratedCP::computeY(const AMMState& st, money x0, int i, int j) const {
    TokensXP xp(st);
    xp[i] = x0 * st.price[i];
    money D = computeD(st);    
    return concentratedCP_solve_y(A, xp, D, i, j) / st.price[j];
}

void ConcentratedCP::computeXPforP(const AMMState& st, money P, TokensXP& xp) const {
    const money D = computeD(st);
    // We solve equation for X using Newton's method and we pick state
    // `st' as initial approximation. It certainly have correct
    // invariant.
    //
    // We also must bracket root otherwise Newton step may drive us
    // into negative x.
    money x_low = 0;
    money x_hi  = 1.0 / 0.0;
    auto update_bracket = [&](money dP){
        if( dP > 0 ) {
            x_hi = xp.x[0];
        } else {
            x_low = xp.x[0];
        }
    };
    // Initial approximation
    xp = TokensXP(st);
    money dP = get_p_concentrated_cp(xp, D, A) - P;
    update_bracket(dP);
    for(int i = 0; i < 255; i++) {
        // Computation of dP/dx is done symboliclly using sympy in
        // concentrated-CP.py
        //
        // VERY ugly at the moment. But will do for early expriments
        money dP_dx;
        const money x = xp.x[0];
        const money y = xp.x[1];
        {
            const money A2 = A*A;
            const money x_y = x + y;
            const money xy = x*y;
            const money x_y2 = x_y*x_y;
            dP_dx
                = 1.0
                / (2*x*(4*A2*xy - x_y2) - 4*xy*(-2*A2*x + x_y) + (A2*x_y - 2*x*(2*A2 - 1))*(D*D))
                * pow(-4*xy*(-2*A2*y + x_y) + 2*y*(4*A2*xy - x_y2) + (A2*x_y - 2*y*(2*A2 - 1))*(D*D), -2)
                * (((-A2*D*D + 8*x*(-2*A2*x + x_y) + 4*xy)*(-4*xy*(-2*A2*y + x_y) + 2*y*(4*A2*xy - x_y2) + (A2*x_y - 2*y*(2*A2 - 1))*(D*D)) + (2*x*(4*A2*xy - x_y2) - 4*xy*(-2*A2*x + x_y) + (A2*x_y - 2*x*(2*A2 - 1))*(D*D))*(8*A2*xy - 4*x*(-2*A2*y + x_y) - 2*x_y2 + 4*xy*(2*A2 - 1) - 4*y*(-2*A2*x + x_y) + (2 - 3*A2)*(D*D)))*(-4*xy*(-2*A2*y + x_y) + 2*y*(4*A2*xy - x_y2) + (A2*x_y - 2*y*(2*A2 - 1))*(D*D)) + (2*x*(4*A2*xy - x_y2) - 4*xy*(-2*A2*x + x_y) + (A2*x_y - 2*x*(2*A2 - 1))*(D*D))*(-4*xy*(-2*A2*y + x_y) + 2*y*(4*A2*xy - x_y2) + (A2*x_y - 2*y*(2*A2 - 1))*(D*D))*(8*A2*xy - 4*x*(-2*A2*y + x_y) - 2*x_y2 + 4*xy*(2*A2 - 1) - 4*y*(-2*A2*x + x_y) + (2 - 3*A2)*(D*D)) + pow(2*x*(4*A2*xy - x_y2) - 4*xy*(-2*A2*x + x_y) + (A2*x_y - 2*x*(2*A2 - 1))*(D*D), 2)*(-A2*D*D + 4*xy + 8*y*(-2*A2*y + x_y)));
        }
        // Compute new estimate for X and revert to bisection if
        // Newton step brings us out of bracket.
        //
        // Note this curve has point where dP/dx=0 so we can't rely
        // that its sign is correct.
        xp.x[0] = x + dP / dP_dx;
        
        if( xp.x[0] < x_low  || xp.x[0] > x_hi ) {
            // std::cout << ">>>>>>>>>>>>>>>> BISECT <<<<<<<<<<<<<<<<\n";
            if( dP > 0 ) {                
                xp.x[0] = (x + x_low) / 2;                
            } else {
                if( std::isinf(x_hi) ) {
                    std::cout << x_low << '\t' << xp.x[0] << '\t' << x_hi <<  std::endl;
                }
                xp.x[0] = (x + x_hi) / 2;
                if( std::isinf(xp.x[0]) ) {
                    throw std::logic_error("XXXZZZZXXX");
                }
            }
        }
        // And Y
        xp.x[1] = concentratedCP_solve_y(A, xp, D, 0, 1);
        // std::cout << "dP = " << dP << std::endl;
        // std::cout << "X[old] = " << x << "\tX[new] = " << xp.x[0]
        //           << "\t("<< x_low << ", " << x_hi
        //           << ") dP/dX = " << dP_dx
        //           << std::endl;
        // std::cout << "D = " << concentratedCP_solve_D(A, xp) << "   [" << D << "]\n";
        // std::cout << "X = " << x << " -> " << xp.x[0] << std::endl;
        // std::cout << "^^^^\n";
        if( mabs( xp.x[0] - x ) / x < 1e-13 ) {
            // std::cout << "^^^^\n";
            return;
        }
        // Convergence is not reached compute new dP
        dP = get_p_concentrated_cp(xp, D, A) - P;
        update_bracket(dP);
    }
    throw std::runtime_error("Convergence failed");
}

money ConcentratedCP::computeP(const AMMState& st) const {
    TokensXP xp(st);
    const money D = computeD(st);
    return get_p_concentrated_cp(xp, D, A);
}

money ConcentratedCP::computeXcp(const AMMState& st) const {
    auto D = computeD(st);
    money X[2];
    for (size_t i = 0; i < 2; i++) {
        X[i] = D  / (2 * st.price[i]);
    }
    return geometric_mean_2(X);
}

money ConcentratedCP::computeD(const AMMState& st) const {
    TokensXP xp(st);
    return concentratedCP_solve_D(A, xp);
}


// ----------------------------------------------------------------
// -- AMM state
// ----------------------------------------------------------------

AMMState::AMMState(const AMMState& old,
                   const Trade&    trade)
{
    *this = old;
    xs[trade.i_buy]  += trade.buy;
    xs[trade.i_sell] -= trade.sell;
}

void FullAMMState::compute(const Curve& curve) {
    xcp   = curve.computeXcp(amm);
    price = curve.computePrice(amm);
}

FullAMMState::FullAMMState(const AMMState &state,
                           const Curve    &curve) :
    amm(state)
{
    compute(curve);
}

FullAMMState::FullAMMState(const FullAMMState &state,
                           const Trade        &trade,
                           const Curve        &curve) :
    amm(state.amm, trade)
{
    compute(curve);
}


// ----------------------------------------------------------------
// -- Trade parameters
// ----------------------------------------------------------------

Trade::Trade(money           amount,
             int             ibuy,
             int             isell,
             const AMMState& amm,
             const Curve&    curve
    )
{
    i_buy  = ibuy;
    i_sell = isell;
    buy    = amount;
    sell   = amm.xs[i_sell] - curve.computeY(amm, amm.xs[i_buy] + buy, i_buy, i_sell);
}

Trade::Trade(const AMMState& from, const AMMState& to)
{
    if( to.xs[0] > from.xs[0] ) {
        buy    = to.xs[0] - from.xs[0];
        sell   = from.xs[1] - to.xs[1];
        i_buy  = 0;
        i_sell = 1;
    } else {
        buy    = to.xs[1] - from.xs[1];
        sell   = from.xs[0] - to.xs[0];
        i_buy  = 1;
        i_sell = 0;
    }
}


Trade Trade::applyFee(money fee) const {
    Trade t(*this);
    t.sell *= 1 - fee;
    return t;
}

money Trade::amountFor(int i) const {
    if( i_buy == i )
        return buy;
    if( i_sell == i )
        return sell;
    return 0;
}

money step_for_price_2(
    const AMMState& state0,
    money p_min,
    money p_max,
    money ext_vol,
    const Curve& curve,
    const Fee&   fee_model,
    money gas_fee,
    money dx
    )
{
    AMMState state = state0;
    Tokens x0 = state.xs;
    money _dx = 0;
    money _dy = 0;
    money x = 0;
    money y = 0;
    money price = 0;
    int _from = 0;
    int _to   = 1;
    if (p_min > 0) {
        _from = 1;
        _to = 0;
    }
    auto step0 = dx / state.price[_from];  // step in units of currency being sold
    auto step = step0;
    money gas = gas_fee / state.price[_from];

    money previous_profit = 0;

    // + (step increases)
    while (true) {
        auto _dx_prev = _dx;
        auto _dy_prev = _dy;

        _dx += step;

        // buy  -> x: first, y: second
        // sell -> x: second, y: first

        x = x0[_from] + _dx;
        y = curve.computeY(state, x, _from, _to);

        state.xs[_from] = x;
        state.xs[_to] = y;
        auto fee_mul = 1.L - fee_model.computeFee(state);

        _dy = (x0[_to] - y) * fee_mul;
        state.xs[_to] = x0[_to] - _dy;

        // price in units d_first / d_second
        if (_from == 0) {
            price = _dx / _dy;
        } else {
            price = _dy / _dx;
        }
        auto v = _dy * state.price[_to];

        state.xs = x0;  // restore the state

        // _from == p.first - buy
        // _from != p.first - sell
        money new_profit;
        if (_from == 0)
            new_profit = (_dx / price - _dx / p_max) * p_max;
        else
            new_profit = (price - p_min) * _dx;

        // printf("*** price=%Lf, min=%Lf, max=%Lf, _dx=%Le, new_p=%Lf, pr_p=%Lf\n", price, p_min, p_max, _dx, new_profit, previous_profit);

        if (new_profit > previous_profit and v <= ext_vol / 2.L) {
            previous_profit = new_profit;
        } else {
            _dx = _dx_prev;
            _dy = _dy_prev;
            break;
        }
        step += step;
    }

    // - (step decreases)
    while (true) {
        auto _dx_prev = _dx;
        auto _dy_prev = _dy;
        if (step < 0) step = -step;
        step /= 2;

        if (step < step0) {
            break;
        }

        for (int ctr=0;ctr<2;ctr++) {
            step = -step;
            _dx = _dx_prev + step;

            x = x0[_from] + _dx;
            y = curve.computeY(state, x, _from, _to);

            state.xs[_from] = x;
            state.xs[_to] = y;
            auto fee_mul = 1.L - fee_model.computeFee(state);

            _dy = (x0[_to] - y) * fee_mul;
            state.xs[_to] = x0[_to] - _dy;

            if (_from == 0) {
                price = _dx / _dy;
            }
            else {
                price = _dy / _dx;
            }
            auto v =  _dy * state.price[_to];
            state.xs = x0;  // restore the state

            // _from == p.first - buy
            // _from != p.first - sell
            money new_profit;
            if (_from == 0)
                new_profit = (_dx / price - _dx / p_max) * p_max;
            else
                new_profit = (price - p_min) * _dx;

            if (new_profit > previous_profit and v <= ext_vol / 2.L) {
                previous_profit = new_profit;
                break;
            } else {
                _dx = _dx_prev;
                _dy = _dy_prev;
            }
        }
    }

    if (_from == 0) {
        price = (_dx + gas) / _dy;  // need to buy higher than without gas
        previous_profit = (_dx / price - _dx / p_max) * p_max;
    }
    else {
        price = _dy / (_dx + gas); // need to sell lower than without gas
        previous_profit = (price - p_min) * _dx;
    }

    if (previous_profit <= 0) _dx = 0;
    return _dx;
}


// ----------------------------------------------------------------
// -- Fee model
// ----------------------------------------------------------------

money Fee::computeTradeFee(const AMMState& state, const Trade& trade) const {
    AMMState st(state, trade);
    return computeFee(st);
}

Fee::~Fee() {}

StdFee::StdFee(money _mid_fee,
               money _out_fee,
               money _fee_gamma,
               money _boost_rate,
               money _boost_mul
    ) :
    mid_fee(_mid_fee),
    out_fee(_out_fee),
    fee_gamma(_fee_gamma),
    boost_rate(_boost_rate / (86400L * 365L)),
    boost_mul(_boost_mul)
{}
StdFee::StdFee(const JSON& json) :
    mid_fee(json["mid_fee"]),
    out_fee(json["out_fee"]),
    fee_gamma(json["fee_gamma"]),
    boost_rate((double)json["boost_rate"] / (86400L * 365L)),
    boost_mul(json["boost_mul"])
{}
StdFee::~StdFee() {}
static Factory<Fee>::Register<StdFee> reg_std_fee("std_fee");

static money reduction_coefficient_2(const TokensXP &x, money gamma) {
    money K = 1.L;
    money S = 0.L;
    for (size_t i = 0; i < 2; i++) S += x[i]; // = sum(x)
    for (size_t i = 0; i < 2; i++)  {
        K *= 2 * x[i] / S;
    }
    if (gamma > 0) {
        K = gamma * K / (gamma * K + 1.L - K);
    }
    return K;
}

money StdFee::computeFee(const AMMState& state) const {
    TokensXP xp(state);
    auto f = reduction_coefficient_2(xp, fee_gamma);
    return (mid_fee * f + out_fee * (1.L - f));
}

money StdFee::localBoostRate(const AMMState& state) const {
    auto local_boost_rate = boost_rate;
    if (mid_fee < out_fee) {
        local_boost_rate *= 1 + (computeFee(state) - mid_fee) / (out_fee - mid_fee) * (boost_mul - 1);
    }
    return local_boost_rate;
}


FlatFee::FlatFee(money _fee,
                 money _boost_rate
    ) :
    fee(_fee),
    boost_rate(_boost_rate / (86400L * 365L))
{}
FlatFee::FlatFee(const JSON& json) :
    fee(json["fee"]),
    boost_rate((double)json["boost_rate"] / (86400L * 365L))
{}
FlatFee::~FlatFee() {}
static Factory<Fee>::Register<FlatFee> reg_flat_fee("flat_fee");

money FlatFee::computeFee(const AMMState& state) const {
    return fee;
}
money FlatFee::localBoostRate(const AMMState& state) const {
    return boost_rate;
}



PriceOracle::State PriceOracle::init(u64 t, const Prices& prices) const {
    PriceOracle::State o;
    o.ma_half_time = ma_half_time;
    o.time         = t;
    o.price        = prices;
    return o;
}

void PriceOracle::State::record(u64 t, const Prices& trade_price) {
    if (t > time) {
        money alpha = powl(0.5, ((money)(t - time) / ma_half_time));
        alpha = std::min(alpha, 1.L);
        const size_t k = 1;
        price.p[1] = trade_price[k] * (1 - alpha) + price.p[1] * alpha;
        time = t;
    }
}


// ----------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------

std::ostream& operator<<(std::ostream& o, const Tokens& tok) {
    o << '[' << tok[0] << ", " << tok[1] << ']';
    return o;
}
std::ostream& operator<<(std::ostream& o, const TokensXP& tok) {
    o << '[' << tok[0] << ", " << tok[1] << ']';
    return o;
}
std::ostream& operator<<(std::ostream& o, const Prices& p) {
    o << '[' << p[0] << ", " << p[1] << ']';
    return o;
}

std::ostream& operator<<(std::ostream& o, const AMMState& amm) {
    o << "AMM{p="<<amm.price<< ", x="<<amm.xs<<"}";
    return o;
}
std::ostream& operator<<(std::ostream& o, const Trade& t) {
    o << "Trade{buy="<<t.buy<< ", sell="<<t.sell<<", i_buy="<<t.i_buy<<", i_sell="<<t.i_sell<<"}";
    return o;
}
