"""Export only reviewed aggregates and plots from the two frozen FineTech sessions."""
import csv
import json
import shutil
from statistics import mean, median, variance

from build_dashboard import ROOT, METHODS, load, collect, SESSIONS

DEST = ROOT / 'results/figures/extended'
METRICS = {'mean_s': 'Sredina', 'p_late': 'Verovatnoća kašnjenja', 'cvar95_s': 'CVaR95'}


def write_table(name, rows):
    with (DEST / name).open('w', encoding='utf8', newline='') as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]), lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)


def variance_plot(rows):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    matplotlib.rcParams['svg.hashsalt'] = 'FineTech-extended'

    fig, ax = plt.subplots(figsize=(10, 4.8))
    for j, (name, color) in enumerate([('Antitetičko', '#c85119'), ('Stratifikovano', '#008269')]):
        values = [r['reduction_pct'] for r in rows if r['campaign'] == 'extended'
                  and r['method'] == METHODS[j + 1]]
        bars = ax.barh([i + .35 * j for i in range(3)], values, .30, label=name, color=color)
        ax.bar_label(bars, labels=[f'{v:.2f}%'.replace('.', ',') for v in values], padding=5)
    ax.set_yticks([.175, 1.175, 2.175], METRICS.values())
    ax.invert_yaxis()
    ax.set_xlim(-55, 100)
    ax.set_xlabel('Smanjenje empirijske varijanse prema običnom MC (%)')
    ax.axvline(0, color='#143145', linewidth=1)
    ax.spines[:].set_visible(False)
    ax.set_title('Extended   /   N = 280 po metodi   /   20 replikacija   /   22 niti', loc='left', pad=16)
    ax.legend(frameon=False, loc='lower right')
    fig.suptitle('Preciznost zavisi od ciljne statistike', fontweight='bold', fontsize=16)
    fig.text(.03, .03, 'Levo od nule varijansa raste. Antitetički parovi najviše pomažu sredini, stratifikacija CVaR95.')
    fig.tight_layout(rect=(0, .075, 1, 1))
    for ext in ('png', 'svg'):
        file = DEST / 'plots' / ('variance_reduction.' + ext)
        fig.savefig(file, dpi=170, metadata={'Date': None} if ext == 'svg' else None)
        if ext == 'svg':
            lines = file.read_text(encoding='utf8').splitlines()
            file.write_text(''.join(line.rstrip() + '\n' for line in lines), encoding='utf8', newline='\n')
    plt.close(fig)


def main():
    metrics, fractions = [], []
    for mode, session in SESSIONS.items():
        dashboard = collect(session, mode)
        runs = load(session / 'mc_replications.csv')
        for metric in METRICS:
            for method in METHODS:
                subset = [r for r in runs if r['n'] == 280 and r['method'] == method]
                values = [r[metric] for r in subset]
                if len(set(r['rep'] for r in subset)) != len(values) or len(values) != (20 if mode == 'extended' else 10):
                    raise ValueError('Unexpected replication count')
                v = variance(values)
                if method == 'plain':
                    ref = v
                point = next(p for p in dashboard['mc']['points'] if p['method'] == method and p['n'] == 280)
                if abs(point[metric]['ratio'] - v / ref) > 1e-10:
                    raise ValueError('Inconsistent dashboard ratio')
                metrics.append(dict(campaign=mode, n=280, method=method, metric=metric, reps=len(values),
                                    average=mean(values), variance=v, reduction_pct=100 * (1 - v / ref)))
        net = {f['id']: f['elapsed_time_s'] for f in load(session / 'phases.csv') if f['phase'] == 'network'}
        bench = load(session / 'benchmark.csv')
        for s in dashboard['hpc']['series']:
            for p in s['points']:
                part = [b for b in bench if b['series'] == 'A' and b['n'] == s['n'] and b['p'] == p['p']]
                fractions.append(dict(campaign=mode, n=s['n'], threads=p['p'], reps=len(part),
                                      network_s=median(net[b['id']] for b in part),
                                      median_pct=median(100 * net[b['id']] / b['total_wall_time_s'] for b in part)))

    extended = SESSIONS['extended']
    plots = DEST / 'plots'
    plots.mkdir(exist_ok=True, parents=True)
    for name in ('scaling', 'efficiency', 'reference', 'combined', 'adaptive', 'route_scores', 'plan'):
        shutil.copyfile(extended / (name + '.csv'), DEST / (name + '.csv'))
    checks = json.loads((extended / 'checks.json').read_text())
    (DEST / 'checks.json').write_text(json.dumps(checks, indent=2) + '\n', encoding='utf8')
    for png in (extended / 'figures').glob('*.png'):
        for file in (png, png.with_suffix('.svg')):
            shutil.copyfile(file, plots / file.name)
    write_table('variance.csv', metrics)
    write_table('network.csv', fractions)
    variance_plot(metrics)


if __name__ == '__main__':
    main()
