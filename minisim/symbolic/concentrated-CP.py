import marimo

__generated_with = "0.25.1"
app = marimo.App(width="medium")


@app.cell
def _():
    import marimo as mo
    from graphlib import TopologicalSorter
    import sympy  as sy
    import sympy
    import matplotlib.pyplot as plt
    import numpy as np
    #--
    from sympy import sqrt,Eq,solve,exp,log,sin,cos,tan,diff,sinh,cosh,acosh,series,pi,idiff,Rational,oo,Symbol,Function
    from sympy.codegen.ast import Assignment,Declaration
    from sympy.codegen.rewriting import create_expand_pow_optimization

    return (
        Assignment,
        Eq,
        Function,
        Rational,
        Symbol,
        TopologicalSorter,
        cosh,
        create_expand_pow_optimization,
        exp,
        mo,
        np,
        plt,
        solve,
        sqrt,
        sy,
        sympy,
    )


@app.cell
def _(sy):
    x,y,s,t,Q,P,R,A,B,D,alpha,gam,n = sy.symbols(r'x y s t Q \bar{P} R A B D \alpha \gamma n', real=True, positive=True)
    phi,Rdot,Rddot = sy.symbols(r'\phi \dot{R} \ddot{R}', real=True)
    dx,dy,a,b = sy.symbols(r'dx dy a b', real=True)
    return A, B, D, Q, R, Rddot, Rdot, a, b, dy, phi, s, x, y


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    # Concentrated CP

    Here we're deriving new AMM curve with following properties:

    1. When imbalance is low it behaves as constant-sum
    2. When imbalance is high it behaves as constant product.

    We'll be studying curves in form:

    $$J\left(\frac{xp_x}{D}, \frac{yp_y}{D}\right) = 0$$

    This reduces problem to study of implicitly defined curves of two paramters. By convention we'll require that $J(1/2, 1/2)=0$. In such formulation curves for constant sum and constant sum are:

    $$ \begin{aligned}
    J_{cp} &= xy - \frac14\\
    J_{cs} &= x+y - 1
    \end{aligned}$$
    """)
    return


@app.cell
def _(Rational, x, y):
    J_cp = x*y - Rational(1,4)
    J_cs = x+y - 1
    return J_cp, J_cs


@app.cell
def _(Eq):
    def dict2Eq(d:dict) -> list[Eq]:
        "Convert dictionary (as returend by solve) into list of equalities"
        return [Eq(k,v) for k,v in d.items()]

    return (dict2Eq,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    It turns out it's convenient to introduce new variables $s$,$Q$:
    """)
    return


@app.cell
def _(Q, dict2Eq, s, sqrt, x, y):
    dct_sQ_xy = {
        s: sqrt(x*y),
        Q: (sqrt(x/y) + sqrt(y/x)) / 2
    }
    dict2Eq(dct_sQ_xy)
    return (dct_sQ_xy,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    ## Inverting $s$, $Q$
    """)
    return


@app.cell
def _(Q, dct_sQ_xy, dict2Eq, s):
    def _lhs(rhs):
        return rhs.subs(dct_sQ_xy).simplify()
    dct_xy_sQ = {
        _lhs(rhs): rhs
        for rhs in [s**2, 2*s*Q]
    }
    dict2Eq(dct_xy_sQ)
    return (dct_xy_sQ,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    We now can easily write constant sum/product curves in new coordinates:
    """)
    return


@app.cell
def _(J_cp, J_cs, dct_xy_sQ):
    [
        J_cp.subs(dct_xy_sQ),
        J_cs.subs(dct_xy_sQ)
    ]
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    # Deriving new curve

    We can now write asymptotics for desired curve:

    $$
    \lim_{Q\to\infty}(s) = \frac{A}{2}
    \qquad
    s(Q) \approx \frac{1}{2Q} \quad \rm{when}\,\, Q\approx1
    $$

    where $A$ has clear interpretation — maximum loss due to imbalance. Let write down equation for constant product and sum again:

    $$s^2=\frac14 \qquad s^2Q^2=\frac14$$

    We'll search curve of form:

    $$s^2f(Q^2)=\frac14$$

    and $f$ should satistfy

    $$\left\{\begin{aligned}
    f(1) &= 1\\
    f'(1) &= 1\\
    \lim_{x\to\infty}f(x) &= \frac{1}{(1-A)^2}
    \end{aligned}\right.$$

    Rational function could work as good candidate
    """)
    return


@app.cell
def _(A, a, b, x):
    f_candidate = (a+x)/(b + (A)**2*x)
    f_candidate
    return (f_candidate,)


@app.cell
def _(Eq, a, b, dict2Eq, f_candidate, solve, x):
    root_ab, = solve([
        Eq(1, f_candidate.subs(x,1)),
        Eq(1, f_candidate.diff(x).subs(x,1)),
    ], (a,b), dict=True)
    dict2Eq(root_ab)
    return (root_ab,)


@app.cell
def _(Q, Rational, f_candidate, root_ab, s, x):
    curve_new = f_candidate.subs(root_ab).subs(x,Q**2)*s**2 - Rational(1,4)
    curve_new = (curve_new * curve_new.as_numer_denom()[1]).simplify()
    curve_new
    return (curve_new,)


@app.cell
def _(curve_new, dct_sQ_xy, x, y):
    curve_xy = (curve_new.subs(dct_sQ_xy) * 16*x*y).simplify()
    curve_xy
    return (curve_xy,)


@app.cell
def _():
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    ## Solving for $D$
    Let now find equation for invariant $D$:
    """)
    return


@app.cell
def _(D, curve_xy, x, y):
    eq_D = (curve_xy.subs({x:x/D, y:y/D})*D**4).simplify()
    eq_D
    return (eq_D,)


@app.cell
def _(D, eq_D, solve):
    root_D2, = solve(eq_D, D**2)
    root_D2
    return (root_D2,)


@app.cell
def _(A, root_D2):
    root_D2.subs(A,1)
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    ## Computing price

    It's well known that price is given by

    $$P = \frac{\partial J/\partial y}{\partial J/\partial x}$$
    """)
    return


@app.cell
def _(eq_D, x, y):
    price_D = (eq_D.diff(y) / eq_D.diff(x)).simplify()
    price_D
    return (price_D,)


@app.cell
def _(curve_xy, x, y):
    price_no_D = (curve_xy.diff(y) / curve_xy.diff(x))
    price_no_D
    return (price_no_D,)


@app.cell
def _(exp, phi, price_no_D, s, x, y):
    price_phi = price_no_D.subs({
        x: s*exp(phi),
        y: s*exp(-phi),
    }).simplify()
    price_phi
    return (price_phi,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    Let study asymptotic behavior
    """)
    return


@app.cell
def _(A, price_phi, s):
    price_phi.subs(s, A/2) 
    return


@app.cell
def _(Rational, phi, price_phi, s):
    price_phi.diff(phi).subs({s:Rational(1,2), phi: 0}).simplify()
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    ## Solving for $Y$ given $X$ (and invariant implitly)
    """)
    return


@app.cell
def _(curve_xy, y):
    newton_step_xy = -(curve_xy / curve_xy.diff(y)).simplify()
    newton_step_xy
    return (newton_step_xy,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    # Solving $x$,$y$ for $\bar{P}$,$D$

    Expression for P expressed in $x$ and $y$ variables is terribly large and not convenient. It's easier to work using different variables:

    $$s=\sqrt{xy}\qquad\phi=\frac{1}{2}\log\frac{x}{y}$$

    We can easily obtain solution for $s^2$ in form

    $$s^2 = \frac{1}{4}(1 - R(\phi))$$
    """)
    return


@app.cell
def _(A, B, Q, cosh, curve_new, phi, s, solve):
    s2_phi, = solve(curve_new.subs({Q: cosh(phi), A**2: 1-B}), s**2)
    s2_phi
    return (s2_phi,)


@app.cell
def _(s2_phi):
    R_phi = -(4*(s2_phi - 0.25)).simplify()
    R_phi
    return (R_phi,)


@app.cell
def _(R_phi, phi):
    Rdot_phi = R_phi.diff(phi).simplify().trigsimp()
    #Rdot_phi = sympy.expand_trig(Rdot_phi).trigsimp()
    Rdot_phi
    return (Rdot_phi,)


@app.cell
def _(Rdot_phi, phi, sympy):
    Rddot_phi = Rdot_phi.diff(phi).simplify()
    Rddot_phi = sympy.expand_trig(Rddot_phi).trigsimp()
    Rddot_phi
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    It's known that we can write AMM price in form:

    $$\bar{P}
    = pe^{2\phi}\frac{s+\dot{s}}{s-\dot{s}}
    = pe^{2\phi}\frac{2s^2+ds^2/d\phi}{2s^2-ds^2/d\phi}$$

    Or after substututing $R$:

    $$\bar{P} = p e^{2\phi} \frac{1 - R - \dot{R}/2}{1 - R + \dot{R}/2}$$
    """)
    return


@app.cell
def _(Function):
    fR = Function("R")
    return (fR,)


@app.cell
def _(fR, phi):
    RR = fR(phi)
    return (RR,)


@app.cell
def _(RR, exp, phi):
    p1 = exp(2*phi) * (1 - RR - RR.diff(phi)/2) / (1 - RR + RR.diff(phi)/2)
    p1
    return (p1,)


@app.cell
def _(R, RR, Rddot, Rdot, p1, phi):
    dp1 = p1.diff(phi).subs({
        RR.diff(phi).diff(phi): Rddot,
        RR.diff(phi): Rdot,
        RR: R,
    }).simplify()
    dp1
    return (dp1,)


@app.cell
def _():
    return


@app.cell
def _():
    return


@app.cell
def _():
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    # Solving $x$,$y$ for $\bar{P}$,$D$
    We know expression for price:

    $$P = \frac{\partial J/\partial y}{\partial J/\partial x}$$

    Unfortunately we can't solve following system symbolically

    $$
    \left\{\begin{aligned}
    J(x/D, y/D) &= 0 \\
    P(x,y) &= P_0
    \end{aligned}\right.
    $$

    so we will fall to solving equation numerically. We arbitrarily pick $x$ as independent variable:

    $$P(x, y(x)) = P_0 $$

    For using Newton's method we need to compute:

    $$
    \frac{dP}{dx}
    = \frac{\partial P}{\partial x} + \frac{\partial P}{\partial y}\frac{dy}{dx}
    = \frac{\partial P}{\partial x} - \frac{1}{P}\frac{\partial P}{\partial y}
    $$
    """)
    return


@app.cell
def _(price_D):
    price = price_D
    return (price,)


@app.cell
def _(price, x, y):
    dP_dx = price.diff(x) - 1/price * price.diff(y)
    dP_dx = dP_dx.simplify()
    dP_dx
    return (dP_dx,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    Expression is terribly large. Maybe it could be simplified
    """)
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    # Code generation
    """)
    return


@app.cell
def _(sy):
    A2,D2,x_y,x_y2,xy = sy.symbols('A2 D2 x_y x_y2 xy')
    return A2, D2, x_y, x_y2, xy


@app.cell
def _(Expr, Symbol, sympy):
    def cse_dict(dct: dict[Symbol, Expr]) -> dict[Symbol, Expr]:
        "Perform CSE on RHS of dictionary and return new dictionary"
        new,rhs = sympy.cse(list(dct.values()), symbols=sympy.numbered_symbols('tmp_'))
        r = {k:v for k,v in zip(dct, rhs)}
        for k,v in new:
            r[k] = v
        return r

    return (cse_dict,)


@app.cell
def _(
    Assignment,
    Expr,
    Symbol,
    TopologicalSorter,
    create_expand_pow_optimization,
    sympy,
):
    def codegen_c(dct:      dict[Symbol,Expr], 
                  declared: list[Symbol]|None = None, 
                  indent:   int = 0
                ) -> str:
        dct = {sym: sympy.sympify(expr) for sym, expr in dct.items()}    
        # Sort expressions in dependency order. Cycles throw erros
        deps: dict[Symbol, set[Symbol]] = {
            sym: {s for s in expr.free_symbols if s in dct}
            for sym, expr in dct.items()
        }
        ordered = TopologicalSorter(deps).static_order()
        code    = [
            ' '*indent + row
            for sym in ordered
            for row in [
                ('' if declared is not None and sym in declared else 'const money ') + 
                sympy.ccode(Assignment(sym, create_expand_pow_optimization(6)(dct[sym])))
            ]
        ]
        return '\n'.join(code)

    return (codegen_c,)


@app.cell
def _(A, A2, x, x_y, x_y2, xy, y):
    dct_CSE = {
        A2:   A*A,
        x_y2: x_y**2,
        x_y:  x+y,
        xy:   x*y
    }

    def manual_CSE(e):
        return e.subs({A*A: A2, x+y: x_y, x*y: xy}).subs(x_y**2, x_y2)

    return dct_CSE, manual_CSE


@app.cell
def _(D2, codegen_c, dct_CSE, manual_CSE, root_D2):
    print(
        codegen_c(dct_CSE | {D2: manual_CSE(root_D2)} )
    )
    return


@app.cell
def _(codegen_c, cse_dict, dct_CSE, dy, manual_CSE, newton_step_xy):
    print(
        codegen_c(cse_dict(dct_CSE | {dy: manual_CSE(newton_step_xy)} ))
    )
    return


@app.cell
def _(Symbol, codegen_c, cse_dict, dct_CSE, manual_CSE, price_no_D):
    print(
        codegen_c(cse_dict(dct_CSE | {Symbol('P'): manual_CSE(price_no_D)} ))
    )
    return


@app.cell
def _(Rddot, Rdot, Symbol, codegen_c, cse_dict, dp1, phi):
    print(
        codegen_c(cse_dict({Symbol('dP'): dp1.subs({Rdot:Symbol('Rdot'), Rddot:Symbol('Rddot'),phi:Symbol('phi')})} ))
    )
    return


@app.cell
def _():
    return


@app.cell
def _(Symbol, codegen_c, cse_dict, dP_dx, dct_CSE, manual_CSE):
    print(
        codegen_c(cse_dict(dct_CSE | {Symbol('dP_dx'): manual_CSE(dP_dx)} ))
    )
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""
    # Plots
    """)
    return


@app.cell
def _(curve_new, s, solve):
    root_s2, = solve(curve_new.simplify(), s**2)
    root_s2
    return (root_s2,)


@app.cell
def _(A, Q, mo, np, plt, root_s2, sympy):
    def _plot(A_):
        fun  = sympy.lambdify((A,Q), root_s2)
        phi  = np.linspace(-1,1, 101)
        Q_   = np.cosh(phi)
        s_   = np.sqrt(fun(A=A_, Q=Q_))
        #---
        _,ax = plt.subplots(1,2, figsize=(10,4.5))
        ax[0].plot(phi, s_)
        ax[0].axhline(0.5*A_, color='k', lw=0.75)
        ax[0].axhline(0.5,    color='k', lw=0.75)
        #
        ax[1].plot( s_*np.exp(phi), s_*np.exp(-phi))
        ax[1].plot( 0.5*np.exp(phi), 0.5*np.exp(-phi), color='k', lw=0.75)
        ax[1].plot( 0.5*A_*np.exp(phi), 0.5*A_*np.exp(-phi), color='k', lw=0.75)
        plt.tight_layout()
        return mo.mpl.interactive(plt.gca())
    _plot(0.9)
    return


@app.cell
def _(A, Q, mo, np, plt, price_no_D, root_s2, sympy, x, y):
    def _plot(A_):
        fun_S = sympy.lambdify((A,Q), root_s2)
        fun_P = sympy.lambdify((A,x,y), price_no_D)
        phi   = np.linspace(-1.4,1.4, 101)
        Q_    = np.cosh(phi)
        s_    = np.sqrt(fun_S(A=A_, Q=Q_))
        x_    = s_*np.exp(phi)
        y_    = s_*np.exp(-phi)
        #---
        _,ax = plt.subplots(1,2, figsize=(10,4.5))
        ax[0].set_title(r"Price vs $\phi$")
        ax[0].plot(phi, fun_P(A=A_, x=x_, y=y_))
        ax[0].plot(phi, np.exp(2*phi), color='k', lw=0.75)
        ax[1].set_title(r"Price vs $x$")
        ax[1].plot(x_, fun_P(A=A_, x=x_, y=y_))
        return mo.mpl.interactive(plt.gca())
    _plot(0.9)
    return


@app.cell
def _():
    return


if __name__ == "__main__":
    app.run()
