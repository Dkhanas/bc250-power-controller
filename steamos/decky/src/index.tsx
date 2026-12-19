import { addEventListener, callable, definePlugin, removeEventListener, toaster } from "@decky/api";
import {
  ButtonItem, DropdownItem, Field, PanelSection, PanelSectionRow, ToggleField,
} from "@decky/ui";
import { useEffect, useRef, useState } from "react";
import { FaBatteryEmpty, FaBatteryFull, FaBatteryHalf, FaBatteryQuarter, FaBatteryThreeQuarters, FaPlug, FaPowerOff } from "react-icons/fa";

interface Controller {
  addr: string; name: string; conn: boolean; bat: number; lvl: string; chg: boolean; usb: boolean; sig?: number;
  last?: number; last_lvl?: string;   // firmware v12.3+: battery when it was last connected
}
interface Status {
  state: string;
  version: string;
  ctrls: Controller[];
  pair: { active: boolean; left: number; seq: number; result: string; name: string };
  wifi: { mode: number; on: boolean; off_in: number };
  auto_off: { min: number; in: number };
}
interface Settings {
  mqtt_host: string; auto_off: number; wifi_mode: number; ha_on: boolean; sound: number;
  buzzer: { usable: boolean };
}
interface Temps { gpu: number | null; cpu: number | null; watt: number | null; front: number | null; back: number | null }
interface State { error: string; status: Status | null; settings?: Settings | null; temps: Temps | null }

const getState = callable<[with_settings: boolean], State>("get_state");
const setSetting = callable<[key: string, value: number], boolean>("set_setting");
const action = callable<[name: string], boolean>("action");

const AUTO_OFF = [[0, "Never"], [15, "15 minutes"], [30, "30 minutes"], [60, "1 hour"], [120, "2 hours"], [180, "3 hours"]] as const;
const SOUND = [[0, "Loud"], [3, "Medium"], [1, "Quiet"], [2, "Off"]] as const;
const WIFI = [[1, "While the console is off"], [0, "Always"], [2, "Only when I turn it on"], [3, "Never"]] as const;
const options = (list: readonly (readonly [number, string])[]) => list.map(([data, label]) => ({ data, label }));

const LEVEL: Record<string, number> = { full: 100, medium: 70, low: 40, critical: 10 };

// Faded = level from when it was last connected, red = 20 % or less
function BatteryIcon({ c }: { c: Controller }) {
  if (c.conn && c.usb) return <FaPlug />;
  const old = !c.conn || (!c.lvl && c.bat < 0);
  const p = old ? LEVEL[c.last_lvl ?? ""] ?? c.last ?? -1 : LEVEL[c.lvl] ?? c.bat;
  if (p < 0) return null;
  const Icon = p > 85 ? FaBatteryFull : p > 60 ? FaBatteryThreeQuarters : p > 35 ? FaBatteryHalf : p > 10 ? FaBatteryQuarter : FaBatteryEmpty;
  return <Icon size="1.4em" color={p <= 20 ? "#f28b82" : undefined} opacity={old ? 0.5 : 1} />;
}

// Connected first, then by name
const sorted = (list: Controller[]) => [...list].sort((a, b) =>
  Number(b.conn) - Number(a.conn) || a.name.localeCompare(b.name) || (a.addr < b.addr ? -1 : 1));

function battery(c: Controller): string {
  const last = c.last !== undefined && c.last >= 0 ? "last: " + (c.last_lvl || c.last + " %") : "";
  if (!c.conn) return "not connected" + (last && " · " + last);
  const parts: string[] = [];
  if (c.usb) parts.push("cable");
  else if (c.lvl) parts.push("battery " + c.lvl);
  else if (c.bat >= 0) parts.push(c.bat + " %");
  else if (last) parts.push(last);
  if (c.chg) parts.push("charging");
  if (c.sig) parts.push("signal " + (c.sig >= -70 ? "good" : c.sig >= -80 ? "fair" : "weak") + " (" + c.sig + " dBm)");
  return parts.join(" · ") || "connected";
}

function Content() {
  const [s, setS] = useState<State | null>(null);
  const [cfg, setCfg] = useState<Settings | null>(null);
  const [problem, setProblem] = useState("");
  const misses = useRef(0);
  const busy = useRef(false);

  useEffect(() => {
    let alive = true;
    let timer: number | undefined;
    let haveCfg = false;
    const tick = async () => {
      if (!busy.current) {
        try {
          const r = await getState(!haveCfg);
          if (!alive) return;
          if (r.status && !r.error) {
            misses.current = 0;
            setProblem("");
            setS(r);
            if (r.settings) { setCfg(r.settings); haveCfg = true; }
          } else if (++misses.current >= 2) {   // one miss is normal while USB re-plugs
            haveCfg = false;
            setProblem(r.error || "no_answer");
          }
        } catch (e) {
          if (alive && ++misses.current >= 2) setProblem("backend");
        }
      }
      if (alive) timer = window.setTimeout(tick, 2000);
    };
    tick();
    return () => { alive = false; window.clearTimeout(timer); };
  }, []);

  const change = async (key: "auto_off" | "sound" | "wifi_mode" | "ha_on", value: number) => {
    const old = cfg;
    if (!old) return;
    busy.current = true;
    setCfg({ ...old, [key]: key === "ha_on" ? value === 1 : value } as Settings);
    let ok = false;
    try { ok = await setSetting(key, value); } catch (e) { /* shown below */ }
    busy.current = false;
    if (!ok) {
      setCfg(old);
      toaster.toast({ title: "BC-250", body: "Not saved: the Pico didn't answer. Try again." });
    }
  };
  const run = async (name: string, failed: string) => {
    let ok = false;
    try { ok = await action(name); } catch (e) { /* shown below */ }
    if (!ok) toaster.toast({ title: "BC-250", body: failed });
  };

  if (problem) {
    const text: Record<string, string> = {
      no_port: "The Pico's USB port (/dev/bc250) isn't there. Check the USB cable, and run steamos/install.sh once.",
      no_answer: "The Pico doesn't answer. This panel needs firmware v12.2 or newer.",
      backend: "The plugin's background part isn't running. Restart the console.",
    };
    return <PanelSection title="Not connected"><PanelSectionRow><Field description={text[problem] ?? problem} /></PanelSectionRow></PanelSection>;
  }
  if (!s?.status || !cfg) return <PanelSection><PanelSectionRow><Field label="Reading the Pico…" /></PanelSectionRow></PanelSection>;

  const st = s.status;
  const t = s.temps;
  const auto = options(AUTO_OFF);
  if (!auto.some((o) => o.data === cfg.auto_off)) auto.push({ data: cfg.auto_off, label: cfg.auto_off + " minutes" });
  const left = st.auto_off.in;
  const ha = cfg.mqtt_host !== "";

  return (
    <>
      {cfg.auto_off > 0 && left >= 0 && <PanelSection>
        <PanelSectionRow>
          <Field label={left <= 60 ? `Turns off in ${left} s` : `Turns off in ${Math.ceil(left / 60)} min`}
            description="if not used. Any controller button starts the time over." focusable><FaPowerOff /></Field>
        </PanelSectionRow>
      </PanelSection>}

      <PanelSection title="Controllers">
        {st.ctrls.length === 0 && <PanelSectionRow><Field label="None paired yet" /></PanelSectionRow>}
        {sorted(st.ctrls).map((c) => (
          <PanelSectionRow key={c.addr}><Field label={c.name} description={battery(c)} focusable><BatteryIcon c={c} /></Field></PanelSectionRow>
        ))}
        <PanelSectionRow>
          <ButtonItem layout="below" disabled={st.pair.active}
            description={st.pair.active ? "Put the new controller in pairing mode now." : undefined}
            onClick={() => run("pair", "Pairing didn't start. Try again.")}>
            {st.pair.active ? `Waiting for a controller… ${st.pair.left} s` : "Pair a new controller"}
          </ButtonItem>
        </PanelSectionRow>
      </PanelSection>

      <PanelSection title="Power">
        <PanelSectionRow>
          <DropdownItem label="Turn off when not used" rgOptions={auto} selectedOption={cfg.auto_off}
            onChange={(o) => change("auto_off", o.data)} />
        </PanelSectionRow>
      </PanelSection>

      <PanelSection title="Sounds">
        <PanelSectionRow>
          <DropdownItem label="Buzzer" rgOptions={options(SOUND)} selectedOption={cfg.sound} disabled={!cfg.buzzer.usable}
            description={cfg.buzzer.usable ? undefined : "No buzzer connected"} onChange={(o) => change("sound", o.data)} />
        </PanelSectionRow>
        <PanelSectionRow>
          <ButtonItem layout="below" disabled={!cfg.buzzer.usable || cfg.sound === 2}
            onClick={() => run("beep", "No sound: the Pico didn't play it.")}>Test</ButtonItem>
        </PanelSectionRow>
      </PanelSection>

      <PanelSection title="Pico Wi-Fi">
        <PanelSectionRow>
          <DropdownItem label="Wi-Fi is on" rgOptions={options(WIFI)} selectedOption={cfg.wifi_mode}
            description="For the phone page. It shares the radio with the controllers."
            onChange={(o) => change("wifi_mode", o.data)} />
        </PanelSectionRow>
        <PanelSectionRow>
          <ButtonItem layout="below" onClick={() => run(st.wifi.on ? "wifi off" : "wifi on", "The Pico didn't answer. Try again.")}>
            {st.wifi.on ? "Turn off now" : "Turn on for 30 minutes"}
          </ButtonItem>
        </PanelSectionRow>
        <PanelSectionRow>
          <ToggleField label="Home Assistant" checked={cfg.ha_on} disabled={!ha}
            description={ha ? undefined : "Set the broker on the phone page first"}
            onChange={(v) => change("ha_on", v ? 1 : 0)} />
        </PanelSectionRow>
      </PanelSection>

      <PanelSection title="Info">
        {t && <PanelSectionRow>
          <Field label="Temperatures" focusable
            description={`GPU ${t.gpu ?? "–"} °C · CPU ${t.cpu ?? "–"} °C · ${t.watt ?? "–"} W · fans ${t.front ?? "–"} / ${t.back ?? "–"} rpm`} />
        </PanelSectionRow>}
        <PanelSectionRow><Field label="Pico firmware" description={st.version} focusable /></PanelSectionRow>
      </PanelSection>
    </>
  );
}

// Sent by main.py 10, 5 and 1 min before the Pico turns the console off
function autoOffWarning(min: number) {
  toaster.toast({
    title: `Turning off in ${min} ${min === 1 ? "minute" : "minutes"}`,
    body: "Press any controller button to stay on.",
    icon: <FaPowerOff />,
    duration: min === 1 ? 20000 : 10000,
    critical: min === 1,
  });
}

export default definePlugin(() => {
  addEventListener<[min: number]>("auto_off_warning", autoOffWarning);
  return {
    name: "BC-250",
    content: <Content />,
    icon: <FaPowerOff />,
    onDismount() { removeEventListener<[min: number]>("auto_off_warning", autoOffWarning); },
  };
});
