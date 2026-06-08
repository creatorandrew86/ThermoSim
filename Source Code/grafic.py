import pandas as pd
import matplotlib.pyplot as plt
import matplotlib.ticker as ticker

df = pd.read_csv("output.csv")

def ore_la_hhmm(x, pos):
    h = int(x)
    m = int((x - h) * 60)
    return f"{h:02d}:{m:02d}"

fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(10, 6), sharex=True)

ax1.plot(df["t"], df["T_camera"], color="tomato")
ax1.set_ylabel("T_camera (°C)")
ax1.grid(True)

ax2.step(df["t"], df["radiator"], color="steelblue", where="post")
ax2.set_ylabel("Radiator (on/off)")
ax2.set_xlabel("Timp (hh:mm)")
ax2.set_yticks([0, 1])
ax2.set_yticklabels(["Off", "On"])
ax2.grid(True)

ax2.xaxis.set_major_formatter(ticker.FuncFormatter(ore_la_hhmm))

plt.tight_layout()
plt.show()