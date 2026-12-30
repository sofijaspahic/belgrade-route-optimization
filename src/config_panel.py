"""Windows configuration panel for Smart Belgrade scenarios (stdlib only)."""
from __future__ import annotations

import argparse
import csv
import queue
import re
import subprocess
import sys
import threading
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CONFIG_DIR = ROOT / "configs"
MODES = ("cars", "bicycles", "pedestrians", "tourists")
PRESETS = {
    "Mali (~100)": CONFIG_DIR / "belgrade_small.yaml",
    "Srednji (~1.000)": CONFIG_DIR / "belgrade_medium.yaml",
    "Veliki (~5.000)": CONFIG_DIR / "belgrade_large.yaml",
}
ATTRACTION_CATALOG = ROOT / "data" / "belgrade" / "attractions_tourist.csv"


def catalog_names() -> list[str]:
    with ATTRACTION_CATALOG.open(encoding="utf-8") as source:
        return [row["name"] for row in csv.DictReader(source)]


def scalar(value: str):
    value = value.strip().split(" #", 1)[0].strip()
    if value.startswith("[") and value.endswith("]"):
        body = value[1:-1].strip()
        return [] if not body else [scalar(part) for part in body.split(",")]
    if value.lower() in {"true", "false"}:
        return value.lower() == "true"
    try:
        return float(value) if any(ch in value for ch in ".eE") else int(value)
    except ValueError:
        return value.strip('"\'')


def read_flat_yaml(path: Path) -> dict[str, object]:
    """Read the simple map/scalar/list subset used by our scenario presets."""
    result: dict[str, object] = {}
    stack: list[tuple[int, str]] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        if not raw.strip() or raw.lstrip().startswith("#"):
            continue
        match = re.match(r"^(\s*)([A-Za-z0-9_]+)\s*:\s*(.*)$", raw)
        if not match:
            continue
        indent, key = len(match.group(1)), match.group(2)
        # Presets use comments after mapping keys (for example
        # ``arrival_rates_per_minute: # ...``).  Such a line still opens a
        # nested mapping; the comment must not be mistaken for its value.
        value = match.group(3).split("#", 1)[0].strip()
        while stack and indent <= stack[-1][0]:
            stack.pop()
        path_keys = [item[1] for item in stack] + [key]
        if value:
            result[".".join(path_keys)] = scalar(value)
        else:
            stack.append((indent, key))
    return result


def list_text(value) -> str:
    if not isinstance(value, list):
        return ""
    return ", ".join(str(int(item)) if isinstance(item, (int, float)) else str(item) for item in value)


def yaml_strings(values: list[str]) -> str:
    return "[" + ", ".join('"' + value.replace('"', '\\"') + '"' for value in values) + "]"


def parse_ids(value: str) -> list[int]:
    if not value.strip():
        return []
    return [int(item) for item in re.split(r"[\s,;]+", value.strip()) if item]


def yaml_ids(value: str) -> str:
    return "[" + ", ".join(str(item) for item in parse_ids(value)) + "]"


def check_presets() -> None:
    required = ["simulation.duration_seconds", "population.cars", "population.mode",
                "traffic_lights.pedestrian_green_seconds"]
    for name, path in PRESETS.items():
        values = read_flat_yaml(path)
        missing = [key for key in required if key not in values]
        if missing:
            raise SystemExit(f"{name}: nedostaje {', '.join(missing)}")
    print("Configuration panel presets: OK")


class ConfigPanel:
    def __init__(self, root):
        import tkinter as tk
        from tkinter import ttk

        self.tk, self.ttk, self.root = tk, ttk, root
        self.vars: dict[str, tk.Variable] = {}
        self.process: subprocess.Popen | None = None
        self.messages: queue.Queue[str] = queue.Queue()

        root.title("Smart Belgrade — podešavanje simulacije")
        root.geometry("980x760")
        root.minsize(820, 650)
        style = ttk.Style()
        if "vista" in style.theme_names():
            style.theme_use("vista")
        style.configure("Title.TLabel", font=("Segoe UI", 18, "bold"))
        style.configure("Subtitle.TLabel", foreground="#53656b")

        outer = ttk.Frame(root, padding=14)
        outer.pack(fill="both", expand=True)
        header = ttk.Frame(outer)
        header.pack(fill="x", pady=(0, 10))
        ttk.Label(header, text="SMART BELGRADE", style="Title.TLabel").pack(side="left")
        self.status = tk.StringVar(value="Spremno")
        ttk.Label(header, textvariable=self.status, style="Subtitle.TLabel").pack(side="right")

        preset_bar = ttk.LabelFrame(outer, text="Scenario", padding=8)
        preset_bar.pack(fill="x", pady=(0, 10))
        self.preset = tk.StringVar(value="Mali (~100)")
        ttk.Label(preset_bar, text="Preset:").pack(side="left")
        preset_box = ttk.Combobox(preset_bar, textvariable=self.preset,
                                  values=list(PRESETS), state="readonly", width=22)
        preset_box.pack(side="left", padx=6)
        ttk.Button(preset_bar, text="Učitaj preset", command=self.load_selected_preset).pack(side="left")
        ttk.Label(preset_bar, text="Ime custom scenarija:").pack(side="left", padx=(22, 4))
        self.vars["name"] = tk.StringVar(value="belgrade_custom")
        ttk.Entry(preset_bar, textvariable=self.vars["name"], width=24).pack(side="left")

        notebook = ttk.Notebook(outer)
        notebook.pack(fill="both", expand=True)
        population = ttk.Frame(notebook, padding=12)
        simulation = ttk.Frame(notebook, padding=12)
        network = ttk.Frame(notebook, padding=12)
        signals = ttk.Frame(notebook, padding=12)
        tourists = ttk.Frame(notebook, padding=12)
        launch = ttk.Frame(notebook, padding=12)
        notebook.add(population, text="Populacija")
        notebook.add(simulation, text="Simulacija i brzine")
        notebook.add(network, text="Područje i mreža")
        notebook.add(signals, text="Semafori")
        notebook.add(tourists, text="Turistički itinerar")
        notebook.add(launch, text="Pokretanje")

        self.build_population_tab(population)
        self.build_simulation_tab(simulation)
        self.build_network_tab(network)
        self.build_signals_tab(signals)
        self.build_tourist_tab(tourists)
        self.build_launch_tab(launch)
        self.load_selected_preset()
        root.after(100, self.poll_messages)
        root.protocol("WM_DELETE_WINDOW", self.close)

    def var(self, key, value=""):
        if key not in self.vars:
            self.vars[key] = self.tk.StringVar(value=str(value))
        return self.vars[key]

    def field(self, parent, row, label, key, default="", column=0, width=15):
        self.ttk.Label(parent, text=label).grid(row=row, column=column, sticky="w", padx=5, pady=5)
        entry = self.ttk.Entry(parent, textvariable=self.var(key, default), width=width)
        entry.grid(row=row, column=column + 1, sticky="ew", padx=5, pady=5)
        return entry

    def build_population_tab(self, parent):
        parent.columnconfigure(1, weight=1)
        parent.columnconfigure(3, weight=1)
        self.ttk.Label(parent, text="Režim populacije:").grid(row=0, column=0, sticky="w", padx=5, pady=5)
        self.vars["population.mode"] = self.tk.StringVar(value="initial")
        self.ttk.Combobox(parent, textvariable=self.vars["population.mode"],
                          values=["initial", "dynamic"], state="readonly", width=16).grid(
                              row=0, column=1, sticky="w", padx=5, pady=5)
        self.ttk.Label(parent, text="Potražnja:").grid(row=0, column=2, sticky="w", padx=5, pady=5)
        self.vars["population.traffic_demand"] = self.tk.StringVar(value="low")
        self.ttk.Combobox(parent, textvariable=self.vars["population.traffic_demand"],
                          values=["low", "normal", "heavy", "custom"], state="readonly", width=16).grid(
                              row=0, column=3, sticky="w", padx=5, pady=5)
        self.field(parent, 1, "Custom množilac", "population.demand_multiplier", "1.0", 0)

        headers = ("Tip", "Maksimalan broj", "Dolazaka/min")
        for col, text in enumerate(headers):
            self.ttk.Label(parent, text=text, font=("Segoe UI", 10, "bold")).grid(
                row=3, column=col, sticky="w", padx=5, pady=(14, 5))
        labels = {"cars": "Automobili", "bicycles": "Biciklisti",
                  "pedestrians": "Pešaci", "tourists": "Turisti"}
        for row, mode in enumerate(MODES, 4):
            self.ttk.Label(parent, text=labels[mode]).grid(row=row, column=0, sticky="w", padx=5, pady=5)
            self.ttk.Entry(parent, textvariable=self.var(f"population.{mode}"), width=18).grid(
                row=row, column=1, sticky="w", padx=5, pady=5)
            self.ttk.Entry(parent, textvariable=self.var(f"population.arrival_rates_per_minute.{mode}"),
                           width=18).grid(row=row, column=2, sticky="w", padx=5, pady=5)
        self.ttk.Label(parent,
            text="Initial: svi su generisani u t=0; zauzeti spawn čeka bez preklapanja.\n"
                 "Dynamic: agenti dolaze po stopama iz tabele, deterministički za isti seed.",
            style="Subtitle.TLabel").grid(row=9, column=0, columnspan=4, sticky="w", padx=5, pady=16)

    def build_simulation_tab(self, parent):
        for col in range(5):
            parent.columnconfigure(col, weight=1 if col in (1, 3) else 0)
        self.field(parent, 0, "Trajanje [s]", "simulation.duration_seconds", "600", 0)
        self.field(parent, 0, "Vremenski korak [s]", "simulation.time_step_seconds", "0.25", 2)
        self.field(parent, 1, "Random seed", "simulation.seed", "42", 0)
        self.field(parent, 1, "CSV stride", "belgrade.csv_stride", "4", 2)
        self.ttk.Label(parent, text="Raspodele brzine [m/s]", font=("Segoe UI", 11, "bold")).grid(
            row=3, column=0, columnspan=5, sticky="w", padx=5, pady=(20, 8))
        for col, text in enumerate(("Tip", "Prosek", "Std. dev.", "Minimum", "Maksimum")):
            self.ttk.Label(parent, text=text).grid(row=4, column=col, sticky="w", padx=5, pady=5)
        labels = {"cars": "Automobili", "bicycles": "Biciklisti",
                  "pedestrians": "Pešaci", "tourists": "Turisti"}
        for row, mode in enumerate(MODES, 5):
            self.ttk.Label(parent, text=labels[mode]).grid(row=row, column=0, sticky="w", padx=5, pady=5)
            for col, key in enumerate(("mean", "stddev", "min", "max"), 1):
                self.ttk.Entry(parent, textvariable=self.var(f"population.speed_mps.{mode}.{key}"),
                               width=12).grid(row=row, column=col, sticky="ew", padx=5, pady=5)

    def build_network_tab(self, parent):
        for col in (1, 3):
            parent.columnconfigure(col, weight=1)
        self.field(parent, 0, "Centar — latitude", "belgrade.center_lat", "44.8082337", 0)
        self.field(parent, 0, "Centar — longitude", "belgrade.center_lon", "20.4638175", 2)
        self.field(parent, 1, "Poluprečnik mape/simulacije [m] (0=ceo grad)",
                   "belgrade.center_radius_m", "3000", 0)
        self.field(parent, 1, "Broj route šablona/mod", "belgrade.route_templates_per_mode", "32", 2)
        self.field(parent, 2, "Zatvorene edge ID", "belgrade.closed_edges", "", 0, width=35)
        self.ttk.Label(parent, text="Spawn i odredišni node ID-jevi (prazno = validan nasumični izbor)",
                       font=("Segoe UI", 11, "bold")).grid(row=4, column=0, columnspan=4,
                                                           sticky="w", padx=5, pady=(20, 8))
        labels = {"cars": "Automobili", "bicycles": "Biciklisti",
                  "pedestrians": "Pešaci", "tourists": "Turisti"}
        for row, mode in enumerate(MODES, 5):
            self.ttk.Label(parent, text=labels[mode]).grid(row=row, column=0, sticky="w", padx=5, pady=5)
            self.ttk.Entry(parent, textvariable=self.var(f"population.spawn_nodes.{mode}"), width=30).grid(
                row=row, column=1, sticky="ew", padx=5, pady=5)
            self.ttk.Label(parent, text="→").grid(row=row, column=2)
            self.ttk.Entry(parent, textvariable=self.var(f"population.destination_nodes.{mode}"), width=30).grid(
                row=row, column=3, sticky="ew", padx=5, pady=5)
        self.vars["data.attractions"] = self.tk.StringVar(value="data/belgrade/attractions_tourist.csv")
        self.ttk.Label(parent, text="Katalog znamenitosti:").grid(row=10, column=0, sticky="w", padx=5, pady=12)
        self.ttk.Combobox(parent, textvariable=self.vars["data.attractions"], state="readonly",
                          values=["data/belgrade/attractions_tourist.csv",
                                  "data/belgrade/attractions_central.csv", "data/belgrade/attractions.csv"],
                          width=42).grid(row=10, column=1, columnspan=3, sticky="w", padx=5, pady=12)

    def build_signals_tab(self, parent):
        parent.columnconfigure(1, weight=1)
        fields = (
            ("Sever–jug zeleno [s]", "traffic_lights.north_south_green_seconds", "25"),
            ("Clearance posle S–J [s]", "traffic_lights.clearance_after_ns_seconds", "3"),
            ("Istok–zapad zeleno [s]", "traffic_lights.east_west_green_seconds", "25"),
            ("Clearance posle I–Z [s]", "traffic_lights.clearance_after_ew_seconds", "3"),
            ("Pešačko zeleno [s]", "traffic_lights.pedestrian_green_seconds", "13"),
            ("Završni clearance [s]", "traffic_lights.final_clearance_seconds", "6"),
        )
        for row, (label, key, default) in enumerate(fields):
            self.field(parent, row, label, key, default, 0)
        self.vars["traffic_lights.stagger_by_node"] = self.tk.BooleanVar(value=True)
        self.ttk.Checkbutton(parent, text="Fazni pomak po čvoru (preporučeno)",
                             variable=self.vars["traffic_lights.stagger_by_node"]).grid(
                                 row=7, column=0, columnspan=2, sticky="w", padx=5, pady=14)
        self.ttk.Label(parent, text="Ovi planovi su sintetički, ne izmereni gradski semaforski podaci.",
                       style="Subtitle.TLabel").grid(row=8, column=0, columnspan=2, sticky="w", padx=5)

    def build_tourist_tab(self, parent):
        parent.columnconfigure(1, weight=1)
        parent.columnconfigure(3, weight=1)
        names = catalog_names()
        self.vars["tourist_itinerary.start"] = self.tk.StringVar(value="Republic Square")
        self.vars["tourist_itinerary.end"] = self.tk.StringVar(value="")
        self.vars["tourist_itinerary.mode"] = self.tk.StringVar(value="walking")
        self.vars["tourist_itinerary.preference"] = self.tk.StringVar(value="shortest_distance")
        self.vars["tourist_itinerary.order"] = self.tk.StringVar(value="predefined")
        self.vars["tourist_itinerary.visit_duration_seconds"] = self.tk.StringVar(value="15")
        self.vars["tourist_itinerary.congestion_metrics"] = self.tk.StringVar(value="")
        self.vars["tourist_itinerary.congestion_window_start"] = self.tk.StringVar(value="")
        self.vars["tourist_itinerary.congestion_window_end"] = self.tk.StringVar(value="")
        self.vars["metrics.snapshot_interval_seconds"] = self.tk.StringVar(value="60")
        self.ttk.Label(parent, text="Početna lokacija:").grid(row=0, column=0, sticky="w", padx=5, pady=5)
        self.ttk.Combobox(parent, textvariable=self.vars["tourist_itinerary.start"],
                          values=names, state="readonly", width=28).grid(
                              row=0, column=1, sticky="ew", padx=5, pady=5)
        self.ttk.Label(parent, text="Krajnja lokacija (opciono):").grid(
            row=0, column=2, sticky="w", padx=5, pady=5)
        self.ttk.Combobox(parent, textvariable=self.vars["tourist_itinerary.end"],
                          values=[""] + names, state="readonly", width=28).grid(
                              row=0, column=3, sticky="ew", padx=5, pady=5)
        self.ttk.Label(parent, text="Atrakcije redom:", font=("Segoe UI", 11, "bold")).grid(
            row=2, column=0, columnspan=4, sticky="w", padx=5, pady=(15, 5))
        order_buttons = self.ttk.Frame(parent)
        order_buttons.grid(row=2, column=2, columnspan=2, sticky="e", padx=5, pady=(15, 5))
        self.ttk.Button(order_buttons, text="↑ Gore", command=lambda: self.move_attractions(-1)).pack(
            side="left", padx=3)
        self.ttk.Button(order_buttons, text="↓ Dole", command=lambda: self.move_attractions(1)).pack(
            side="left", padx=3)
        self.attraction_listbox = self.tk.Listbox(parent, selectmode="multiple", exportselection=False,
                                                   height=8)
        for name in names:
            self.attraction_listbox.insert("end", name)
            if name in {"Skadarlija", "Tašmajdan", "Nikola Tesla Museum"}:
                self.attraction_listbox.selection_set("end")
        self.attraction_listbox.grid(row=3, column=0, columnspan=4, sticky="nsew", padx=5, pady=5)
        parent.rowconfigure(3, weight=1)
        self.vars["tourist_itinerary.attractions"] = self.tk.StringVar(value="")
        self.ttk.Label(parent, text="Način").grid(row=4, column=0, sticky="w", padx=5, pady=5)
        self.ttk.Combobox(parent, textvariable=self.vars["tourist_itinerary.mode"],
                          values=["walking", "cycling"], state="readonly", width=22).grid(
                              row=4, column=1, sticky="ew", padx=5, pady=5)
        self.ttk.Label(parent, text="Preferencija").grid(row=4, column=2, sticky="w", padx=5, pady=5)
        self.ttk.Combobox(parent, textvariable=self.vars["tourist_itinerary.preference"],
                          values=["shortest_distance", "shortest_time", "congestion_aware_time"],
                          state="readonly", width=25).grid(
                              row=4, column=3, sticky="ew", padx=5, pady=5)
        self.field(parent, 5, "Trajanje posete [s] (-1=katalog)",
                   "tourist_itinerary.visit_duration_seconds", "15", 0)
        self.field(parent, 5, "Snimak gužve svakih [s]", "metrics.snapshot_interval_seconds", "60", 2)
        self.field(parent, 6, "CSV gužve za congestion-aware",
                   "tourist_itinerary.congestion_metrics", "", 0, width=45)
        self.field(parent, 7, "Prozor gužve od [s] (prazno=sve)",
                   "tourist_itinerary.congestion_window_start", "", 0)
        self.field(parent, 7, "do [s]", "tourist_itinerary.congestion_window_end", "", 2)
        self.ttk.Label(parent,
            text="Redosled je u ovoj fazi unapred definisan. Congestion-aware zahteva postojeći CSV snimak; "
                 "optimizacija redosleda ostaje za buduću HPC fazu.",
            style="Subtitle.TLabel", wraplength=820).grid(
                row=8, column=0, columnspan=4, sticky="w", padx=5, pady=12)

    def build_launch_tab(self, parent):
        parent.columnconfigure(0, weight=1)
        options = self.ttk.Frame(parent)
        options.grid(row=0, column=0, sticky="ew")
        self.vars["visualize"] = self.tk.BooleanVar(value=True)
        self.vars["headless"] = self.tk.BooleanVar(value=False)
        self.vars["build"] = self.tk.BooleanVar(value=False)
        self.vars["threads"] = self.tk.StringVar(value="4")
        self.ttk.Checkbutton(options, text="Otvori vizualizaciju", variable=self.vars["visualize"]).pack(side="left", padx=5)
        self.ttk.Checkbutton(options, text="Headless (bez trajectories.csv)", variable=self.vars["headless"]).pack(side="left", padx=12)
        self.ttk.Checkbutton(options, text="Build i testovi pre pokretanja", variable=self.vars["build"]).pack(side="left", padx=12)
        self.ttk.Label(options, text="Niti:").pack(side="left", padx=(18, 4))
        self.ttk.Spinbox(options, from_=1, to=128, textvariable=self.vars["threads"], width=6).pack(side="left")

        buttons = self.ttk.Frame(parent)
        buttons.grid(row=1, column=0, sticky="ew", pady=12)
        self.ttk.Button(buttons, text="Sačuvaj YAML", command=self.save_config).pack(side="left", padx=5)
        self.start_button = self.ttk.Button(buttons, text="▶ Sačuvaj i pokreni", command=self.start)
        self.start_button.pack(side="left", padx=5)
        self.stop_button = self.ttk.Button(buttons, text="■ Zaustavi", command=self.stop, state="disabled")
        self.stop_button.pack(side="left", padx=5)
        self.ttk.Button(buttons, text="Otvori rezultate", command=self.open_results).pack(side="right", padx=5)

        self.log = self.tk.Text(parent, height=22, wrap="word", bg="#0d171a", fg="#d8e8e6",
                                insertbackground="white", font=("Consolas", 9))
        self.log.grid(row=2, column=0, sticky="nsew")
        parent.rowconfigure(2, weight=1)
        scrollbar = self.ttk.Scrollbar(parent, orient="vertical", command=self.log.yview)
        scrollbar.grid(row=2, column=1, sticky="ns")
        self.log.configure(yscrollcommand=scrollbar.set)

    def set_value(self, key: str, value):
        if key == "tourist_itinerary.attractions" and hasattr(self, "attraction_listbox"):
            wanted = [str(item) for item in value] if isinstance(value, list) else []
            current = [self.attraction_listbox.get(index)
                       for index in range(self.attraction_listbox.size())]
            ordered = wanted + [name for name in current if name not in set(wanted)]
            self.attraction_listbox.delete(0, "end")
            for name in ordered:
                self.attraction_listbox.insert("end", name)
            self.attraction_listbox.selection_set(0, len(wanted) - 1) if wanted else None
            self.vars[key].set(list_text(value))
            return
        if key not in self.vars:
            return
        variable = self.vars[key]
        if isinstance(variable, self.tk.BooleanVar):
            variable.set(bool(value))
        elif isinstance(value, list):
            variable.set(list_text(value))
        else:
            variable.set(str(value))

    def selected_attractions(self) -> list[str]:
        return [self.attraction_listbox.get(index) for index in self.attraction_listbox.curselection()]

    def move_attractions(self, direction: int):
        selected = set(self.selected_attractions())
        if not selected:
            return
        order = [self.attraction_listbox.get(index) for index in range(self.attraction_listbox.size())]
        indices = range(1, len(order)) if direction < 0 else range(len(order) - 2, -1, -1)
        for index in indices:
            other = index - 1 if direction < 0 else index + 1
            if order[index] in selected and order[other] not in selected:
                order[index], order[other] = order[other], order[index]
        self.attraction_listbox.delete(0, "end")
        for name in order:
            self.attraction_listbox.insert("end", name)
        for index, name in enumerate(order):
            if name in selected:
                self.attraction_listbox.selection_set(index)

    def load_selected_preset(self):
        path = PRESETS[self.preset.get()]
        values = read_flat_yaml(path)
        for key, value in values.items():
            self.set_value(key, value)
        # Never overwrite a shipped preset when the user saves from the UI.
        self.vars["name"].set(path.stem + "_custom")
        self.status.set(f"Učitan {path.name}")

    def number(self, key, kind=float, minimum=None):
        value = kind(self.vars[key].get())
        if minimum is not None and value < minimum:
            raise ValueError(f"{key} mora biti ≥ {minimum}")
        return value

    def validate(self):
        from tkinter import messagebox
        try:
            for mode in MODES:
                self.number(f"population.{mode}", int, 0)
                self.number(f"population.arrival_rates_per_minute.{mode}", float, 0)
                low = self.number(f"population.speed_mps.{mode}.min", float, 0.01)
                high = self.number(f"population.speed_mps.{mode}.max", float, low)
                mean = self.number(f"population.speed_mps.{mode}.mean", float, low)
                if mean > high:
                    raise ValueError(f"Prosečna brzina za {mode} mora biti između min i max")
                self.number(f"population.speed_mps.{mode}.stddev", float, 0)
                parse_ids(self.vars[f"population.spawn_nodes.{mode}"].get())
                parse_ids(self.vars[f"population.destination_nodes.{mode}"].get())
            self.number("simulation.duration_seconds", float, 0.01)
            dt = self.number("simulation.time_step_seconds", float, 0.05)
            if dt > 0.5:
                raise ValueError("Vremenski korak mora biti između 0.05 i 0.50 s. To nije brzina reprodukcije animacije.")
            self.number("simulation.seed", int, 0)
            self.number("threads", int, 1)
            self.number("tourist_itinerary.visit_duration_seconds", float, -1)
            self.number("metrics.snapshot_interval_seconds", float, 0.01)
            parse_ids(self.vars["belgrade.closed_edges"].get())
            selected = self.selected_attractions()
            start = self.vars["tourist_itinerary.start"].get().strip()
            if self.number("population.tourists", int, 0) > 0 and (not start or not selected):
                raise ValueError("Za turiste izaberi početak i najmanje jednu atrakciju")
            if start in selected:
                raise ValueError("Početna lokacija ne treba ponovo da bude izabrana kao atrakcija")
            if self.vars["tourist_itinerary.mode"].get() not in {"walking", "cycling"}:
                raise ValueError("Način turističkog kretanja mora biti walking ili cycling")
            preference = self.vars["tourist_itinerary.preference"].get()
            if preference not in {"shortest_distance", "shortest_time", "congestion_aware_time"}:
                raise ValueError("Nepoznata preferencija turističke rute")
            if preference == "congestion_aware_time" and not self.vars[
                    "tourist_itinerary.congestion_metrics"].get().strip():
                raise ValueError("Congestion-aware ruta zahteva ulazni CSV sa metrikama gužve")
            window_start = self.vars["tourist_itinerary.congestion_window_start"].get().strip()
            window_end = self.vars["tourist_itinerary.congestion_window_end"].get().strip()
            if bool(window_start) != bool(window_end):
                raise ValueError("Za vremenski prozor gužve unesi i početak i kraj, ili ostavi oba prazna")
            if window_start and float(window_start) > float(window_end):
                raise ValueError("Početak vremenskog prozora gužve ne sme biti posle kraja")
            cycle = sum(self.number(key, float, 0) for key in (
                "traffic_lights.north_south_green_seconds", "traffic_lights.clearance_after_ns_seconds",
                "traffic_lights.east_west_green_seconds", "traffic_lights.clearance_after_ew_seconds",
                "traffic_lights.pedestrian_green_seconds", "traffic_lights.final_clearance_seconds"))
            if cycle <= 0:
                raise ValueError("Semaforski ciklus mora biti duži od 0")
            name = self.vars["name"].get().strip()
            if not re.fullmatch(r"[A-Za-z0-9_-]+", name):
                raise ValueError("Ime scenarija sme da sadrži slova, brojeve, _ i -")
            return True
        except (ValueError, KeyError) as exc:
            messagebox.showerror("Neispravna konfiguracija", str(exc))
            return False

    def config_text(self) -> str:
        get = lambda key: self.vars[key].get()
        name = get("name").strip()
        lines = [
            f"name: {name}", "data:", "  belgrade: data/belgrade",
            f"  attractions: {get('data.attractions')}", "", "simulation:",
            f"  duration_seconds: {get('simulation.duration_seconds')}",
            f"  time_step_seconds: {get('simulation.time_step_seconds')}",
            f"  seed: {get('simulation.seed')}", "", "population:",
            f"  mode: {get('population.mode')}",
            f"  traffic_demand: {get('population.traffic_demand')}",
            f"  demand_multiplier: {get('population.demand_multiplier')}",
        ]
        for mode in MODES:
            lines.append(f"  {mode}: {get('population.' + mode)}")
        lines += ["  arrival_rates_per_minute:"]
        for mode in MODES:
            lines.append(f"    {mode}: {get('population.arrival_rates_per_minute.' + mode)}")
        lines += ["  speed_mps:"]
        for mode in MODES:
            lines.append(f"    {mode}:")
            for key in ("mean", "stddev", "min", "max"):
                lines.append(f"      {key}: {get('population.speed_mps.' + mode + '.' + key)}")
        for group in ("spawn_nodes", "destination_nodes"):
            lines.append(f"  {group}:")
            for mode in MODES:
                lines.append(f"    {mode}: {yaml_ids(get('population.' + group + '.' + mode))}")
        selected = self.selected_attractions()
        congestion_window = ""
        if get('tourist_itinerary.congestion_window_start').strip():
            congestion_window = (f"  congestion_window_s: [{get('tourist_itinerary.congestion_window_start')}, "
                                 f"{get('tourist_itinerary.congestion_window_end')}]\n")
        lines += ["", "tourist_itinerary:",
                  f"  start: \"{get('tourist_itinerary.start')}\"",
                  f"  attractions: {yaml_strings(selected)}",
                  f"  end: \"{get('tourist_itinerary.end')}\"",
                  f"  mode: {get('tourist_itinerary.mode')}",
                  f"  preference: {get('tourist_itinerary.preference')}",
                  "  order: predefined",
                  f"  visit_duration_seconds: {get('tourist_itinerary.visit_duration_seconds')}",
                  f"  congestion_metrics: \"{get('tourist_itinerary.congestion_metrics')}\"",
                  congestion_window.rstrip(),
                  "", "metrics:",
                  f"  snapshot_interval_seconds: {get('metrics.snapshot_interval_seconds')}"]
        lines += ["", "traffic_lights:"]
        for key in ("north_south_green_seconds", "clearance_after_ns_seconds",
                    "east_west_green_seconds", "clearance_after_ew_seconds",
                    "pedestrian_green_seconds", "final_clearance_seconds"):
            lines.append(f"  {key}: {get('traffic_lights.' + key)}")
        stagger = "true" if self.vars["traffic_lights.stagger_by_node"].get() else "false"
        lines += [f"  stagger_by_node: {stagger}", "", "belgrade:",
                  f"  route_templates_per_mode: {get('belgrade.route_templates_per_mode')}",
                  f"  csv_stride: {get('belgrade.csv_stride')}",
                  f"  center_lat: {get('belgrade.center_lat')}",
                  f"  center_lon: {get('belgrade.center_lon')}",
                  f"  center_radius_m: {get('belgrade.center_radius_m')}",
                  f"  closed_edges: {yaml_ids(get('belgrade.closed_edges'))}", "", "output:",
                  f"  trajectories: results/outputs/{name}/trajectories.csv",
                  f"  edge_metrics: results/outputs/{name}/edge_metrics.csv",
                  f"  population_metrics: results/outputs/{name}/population_metrics.csv",
                  f"  tourist_metrics: results/outputs/{name}/tourist_metrics.csv",
                  f"  congestion_snapshots: results/outputs/{name}/congestion_snapshots.csv", ""]
        return "\n".join(lines)

    def save_config(self, show_message=True):
        from tkinter import messagebox
        if not self.validate():
            return None
        path = CONFIG_DIR / f"{self.vars['name'].get().strip()}.yaml"
        path.write_text(self.config_text(), encoding="utf-8")
        self.status.set(f"Sačuvan {path.name}")
        if show_message:
            messagebox.showinfo("Smart Belgrade", f"Konfiguracija je sačuvana:\n{path}")
        return path

    def start(self):
        from tkinter import messagebox
        if self.process and self.process.poll() is None:
            messagebox.showwarning("Simulacija radi", "Prvo zaustavi trenutno pokretanje.")
            return
        path = self.save_config(show_message=False)
        if not path:
            return
        output_folder = ROOT / "results" / "outputs" / self.vars["name"].get().strip()
        if output_folder.exists() and any(output_folder.iterdir()):
            if not messagebox.askyesno(
                    "Postojeći rezultati",
                    f"Folder već sadrži rezultate:\n{output_folder}\n\nNastavak može prepisati CSV fajlove. Nastaviti?"):
                self.status.set("Pokretanje otkazano — rezultati nisu menjani")
                return
        command = ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                   str(ROOT / "START_SCENARIO.ps1"), "-Config", str(path),
                   "-Threads", self.vars["threads"].get()]
        if not self.vars["visualize"].get():
            command.append("-NoVisualization")
        if self.vars["headless"].get():
            command.append("-Headless")
        if not self.vars["build"].get():
            command.append("-SkipBuild")
        flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        try:
            self.process = subprocess.Popen(command, cwd=ROOT, stdout=subprocess.PIPE,
                                            stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                                            errors="replace", creationflags=flags)
        except OSError as exc:
            messagebox.showerror("Pokretanje nije uspelo", str(exc))
            return
        self.log.delete("1.0", "end")
        self.status.set("Simulacija radi…")
        self.start_button.configure(state="disabled")
        self.stop_button.configure(state="normal")
        threading.Thread(target=self.read_process, daemon=True).start()

    def read_process(self):
        assert self.process and self.process.stdout
        for line in self.process.stdout:
            self.messages.put(line)
        code = self.process.wait()
        self.messages.put(f"\n[Proces završen, kod {code}]\n")
        self.messages.put("__DONE__" + str(code))

    def poll_messages(self):
        try:
            while True:
                message = self.messages.get_nowait()
                if message.startswith("__DONE__"):
                    code = int(message[8:])
                    self.status.set("Završeno" if code == 0 else f"Greška ({code})")
                    self.start_button.configure(state="normal")
                    self.stop_button.configure(state="disabled")
                else:
                    self.log.insert("end", message)
                    self.log.see("end")
        except queue.Empty:
            pass
        self.root.after(100, self.poll_messages)

    def stop(self):
        if not self.process or self.process.poll() is not None:
            return
        subprocess.run(["taskkill", "/PID", str(self.process.pid), "/T", "/F"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0), check=False)
        self.status.set("Zaustavljanje…")

    def open_results(self):
        name = self.vars["name"].get().strip()
        folder = ROOT / "results" / "outputs" / name
        folder.mkdir(parents=True, exist_ok=True)
        subprocess.Popen(["explorer.exe", str(folder)])

    def close(self):
        if self.process and self.process.poll() is None:
            self.stop()
        self.root.destroy()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", help="validate bundled presets without opening the UI")
    args = parser.parse_args()
    if args.check:
        check_presets()
        return
    import tkinter as tk
    root = tk.Tk()
    ConfigPanel(root)
    root.mainloop()


if __name__ == "__main__":
    main()
