
# GBM.md (brief)
Uses discretized GBM:
S(t+dt) = S(t) * exp((mu - 0.5*sigma^2)dt + sigma*sqrt(dt)*Z)
Z from Box-Muller transform.
Spread is 0.05%-0.2% of price.
