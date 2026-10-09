import marimo

__generated_with = "0.15.2"
app = marimo.App(width="medium")


@app.cell
def _():
    import marimo as mo
    import sympy  as sy
    from sympy import sqrt,Eq,solve,sin,cos,tan,diff,cosh,acosh,series,pi,idiff,Rational,oo
    return Eq, Rational, mo, solve, sqrt, sy


@app.cell
def _(sy):
    x,y,s,t,Q,P,R,phi,A,D,alpha,gam,n = sy.symbols(r'x y s t Q \bar{P} R \phi A D \alpha \gamma n', real=True, positive=True)
    dx,dy,a,b = sy.symbols(r'dx dy a b', real=True)
    return A, D, Q, a, b, s, x, y


@app.cell(hide_code=True)
def _(mo):
    mo.md(
        r"""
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
    \end{aligned}
    $$
    """
    )
    return


@app.cell
def _(Rational, x, y):
    J_cp = x*y - Rational(1,4)
    J_cs = x+y - 1
    return J_cp, J_cs


@app.cell
def _(Eq):
    def dict2Eq(d:dict) -> list[Eq]:
        "Convert dictionary (as retruend by solve) into list of equalities"
        return [Eq(k,v) for k,v in d.items()]
    return (dict2Eq,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""It turns out it's convenient to introduce new variables $s$,$Q$:""")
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
    mo.md(r"""## Inverting $s$, $Q$""")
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
    mo.md(r"""We now can easily write constant sum/product curves in new coordinates:""")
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
    mo.md(
        r"""
    # Deriving new curve

    We can now write asymptotics for desired curve:

    $$
    \lim_{Q\to\infty}(s) = A/2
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
    \lim_{x\to\infty}f(x) &= \frac{1}{A^2}
    \end{aligned}\right.$$

    Rational function could work as good candidate
    """
    )
    return


@app.cell
def _(A, a, b, x):
    f_candidate = (a+x)/(b + A**2*x)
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
def _(A, Q, Rational, f_candidate, root_ab, s, x):
    curve_new = f_candidate.subs(root_ab).subs(x,Q**2)*s**2 - Rational(1,4)
    curve_new = curve_new * (A**2*Q**2 - 2*A**2 + 1)
    curve_new
    return (curve_new,)


@app.cell
def _(curve_new, dct_sQ_xy, x, y):
    curve_xy = (curve_new.subs(dct_sQ_xy) * 16*x*y).simplify()
    curve_xy
    return (curve_xy,)


@app.cell(hide_code=True)
def _(mo):
    mo.md(
        r"""
    ## Solving for $D$
    Let now find equation for invariant $D$:
    """
    )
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


@app.cell
def _(root_D2, sy):
    sy.ccode(root_D2)
    return


@app.cell(hide_code=True)
def _(mo):
    mo.md(r"""## Solving for $Y$ given $X$ (and invariant implitly)""")
    return


@app.cell
def _(curve_xy, y):
    newton_step_xy = -(curve_xy / curve_xy.diff(y)).simplify()
    newton_step_xy
    return (newton_step_xy,)


@app.cell
def _(newton_step_xy, sy):
    print(sy.ccode(newton_step_xy))
    return


@app.cell
def _():
    return


if __name__ == "__main__":
    app.run()
