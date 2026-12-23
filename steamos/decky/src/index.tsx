import { addEventListener, callable, definePlugin, removeEventListener, toaster } from "@decky/api";
import {
  ButtonItem, DialogBody, DialogButton, DialogButtonPrimary, DialogHeader, DropdownItem, Field, Focusable, ModalRoot, PanelSection,
  PanelSectionRow, showModal, Spinner, TextField, ToggleField,
} from "@decky/ui";
import { useEffect, useRef, useState, type CSSProperties, type JSX as ReactJSX, type ReactNode } from "react";
import {
  FaBatteryEmpty, FaBatteryFull, FaBatteryHalf, FaBatteryQuarter, FaBatteryThreeQuarters, FaBolt, FaCheck, FaClock, FaDownload, FaFan, FaGamepad, FaLock, FaMemory, FaMicrochip, FaMobileAlt, FaPlug, FaPowerOff, FaThermometerHalf, FaVolumeUp, FaWifi,
} from "react-icons/fa";

declare global { namespace JSX {   // for <div>, <svg> and children
  interface IntrinsicElements extends ReactJSX.IntrinsicElements {}
  interface ElementChildrenAttribute { children: {} }
} }

interface Controller {
  addr: string; name: string; conn: boolean; bat: number; lvl: string; chg: boolean; usb: boolean; sig?: number;
  last?: number; last_lvl?: string;   // firmware battery when it was last connected
}
interface Status {
  state: string;
  version: string;
  ctrls: Controller[];
  pair: { active: boolean; left: number; seq: number; result: string; name: string };
  // last: how the last connection ended ("" = not tried yet, "ok", or what went wrong); rssi from then
  wifi: { mode: number; on: boolean; off_in: number; ssid?: string; up?: boolean; last?: string; rssi?: number };
  auto_off: { min: number; in: number };
}
interface Settings {
  auto_off: number; wifi_mode: number; sound: number;
  buzzer: { usable: boolean };
}
interface Temps { gpu: number | null; cpu: number | null; watt: number | null; front: number | null; back: number | null }
// step: "" = nothing to do, busy (phase 0-3, see PHASES), ready = the Pico finishes at the next shutdown, done, error; text in words
interface Update { version: string; latest: string; available: boolean; step: string; text: string; percent: number | null; phase: number | null;
  channel?: string; source?: string; console?: string; pico?: string; console_part?: boolean; pico_part?: boolean }
interface Fan { name: string; rpm: number }
interface Vram { used: number; total: number }   // GB
interface State { vram?: Vram | null; ram_free?: number | null; disk_free?: number | null;   // GB
  fans?: Fan[]; update?: Update | null; error: string; status: Status | null; settings?: Settings | null; temps: Temps | null }

const getState = callable<[with_settings: boolean], State>("get_state");
const setSetting = callable<[key: string, value: number], boolean>("set_setting");
const updateStart = callable<[], string>("update_start");
const updateLook = callable<[], { ok: boolean; text: string }>("update_look");
const setChannel = callable<[channel: string], boolean>("set_channel");
const CHANNELS = [{ data: "release", label: "Stable versions" }, { data: "dev", label: "Test versions (dev branch)" }];
const action = callable<[name: string], boolean>("action");

interface Test { state?: string; ok?: boolean; seq?: number; ssid?: string; msg?: string; ip?: string; inet?: string; reach?: string; fresh?: boolean }
const wifiTest = callable<[copy: boolean], Test>("wifi_test");
const wifiJoin = callable<[ssid: string, password: string], Test>("wifi_join");
interface Net { ssid: string; rssi: number; lock: boolean }
const wifiNetworks = callable<[search: boolean], { scanning: boolean; list: Net[] } | null>("wifi_networks");
const wifiResult = callable<[], Test | null>("wifi_result");

const AUTO_OFF = [[0, "Never"], [15, "15 minutes"], [30, "30 minutes"], [60, "1 hour"], [120, "2 hours"], [180, "3 hours"]] as const;
const SOUND = [[0, "Loud"], [3, "Medium"], [1, "Quiet"], [2, "Off"]] as const;
const options = (list: readonly (readonly [number, string])[]) => list.map(([data, label]) => ({ data, label }));

const LEVEL: Record<string, number> = { full: 100, medium: 70, low: 40, critical: 10 };

const GREEN = "#59bf40", RED = "#f2665a", YELLOW = "#f5b942", MUTED = "rgba(255,255,255,.55)";

// Round coloured icon in front of a line
function Badge({ color, children }: { color: string; children: ReactNode }) {
  return <div style={{ width: 34, height: 34, borderRadius: "50%", flex: "none", display: "flex", alignItems: "center", justifyContent: "center",
    fontSize: 17, color, background: `color-mix(in srgb, ${color} 18%, transparent)` }}>{children}</div>;
}

// Battery icon and level. Faded = from when it was last connected, red = 20 % or less
function Battery({ c }: { c: Controller }) {
  const old = !c.conn || (!c.lvl && c.bat < 0);
  const p = c.conn && c.usb ? 100 : old ? LEVEL[c.last_lvl ?? ""] ?? c.last ?? -1 : LEVEL[c.lvl] ?? c.bat;
  if (p < 0) return null;
  const color = p <= 20 ? RED : p <= 40 ? YELLOW : GREEN;
  const Icon = c.conn && c.usb ? FaPlug : p > 85 ? FaBatteryFull : p > 60 ? FaBatteryThreeQuarters : p > 35 ? FaBatteryHalf : p > 10 ? FaBatteryQuarter : FaBatteryEmpty;
  return <div style={{ display: "flex", alignItems: "center", gap: 7, opacity: old ? 0.5 : 1, whiteSpace: "nowrap" }}>
    <Icon size="1.6em" color={color} />
    <span>{c.conn && c.usb ? "Cable" : <>{c.chg && <FaBolt size=".8em" />} {p} %</>}</span>
  </div>;
}

// Connected first, then by name
const sorted = (list: Controller[]) => [...list].sort((a, b) =>
  Number(b.conn) - Number(a.conn) || a.name.localeCompare(b.name) || (a.addr < b.addr ? -1 : 1));

// hot: red from this value up; low: red below this value (yellow comes a bit earlier)
function Tile({ icon, value, unit, hot, low, label }: { icon: ReactNode; value: number | string | null; unit: string; hot?: number; low?: number; label?: string }) {
  const color = typeof value !== "number" ? undefined
    : hot ? (value >= hot ? RED : value >= hot - 10 ? YELLOW : undefined)
    : low ? (value < low ? RED : value < low + 0.5 ? YELLOW : undefined) : undefined;
  return <div style={{ flex: 1, minWidth: 0, textAlign: "center", padding: "9px 2px 8px", borderRadius: 8, background: "rgba(255,255,255,.07)" }}>
    <div style={{ fontSize: 14, color: MUTED, height: 18, whiteSpace: "nowrap", overflow: "hidden", textOverflow: "ellipsis" }}>{icon}{label && <span style={{ fontSize: 11 }}> {label}</span>}</div>
    <div style={{ fontSize: 17, fontWeight: 700, color, whiteSpace: "nowrap" }}>{low && typeof value === "number" ? value.toFixed(1) : value ?? "–"}<span style={{ fontSize: 11, fontWeight: 400, color: MUTED }}> {unit}</span></div>
  </div>;
}

// Four bars, as on the phone page
function Bars({ rssi }: { rssi: number }) {
  const n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
  return <svg viewBox="0 0 16 12" width="20" style={{ flex: "none" }} fill="currentColor">
    {[0, 1, 2, 3].map((i) => <rect key={i} x={i * 4} y={9 - i * 3} width={3} height={3 + i * 3} rx={1} opacity={i < n ? 1 : 0.3} />)}
  </svg>;
}

// Result of a Wi-Fi test in plain words
function testText(t: Test): string {
  if (t.state !== "ok") return `${t.ssid ? `Couldn't connect to ${t.ssid}: ` : ""}${t.msg || "no answer"}.`;
  if (t.reach !== "ok") return `Connected to ${t.ssid}, but your phone can't reach the Pico there. Is it a guest network?`;
  return t.inet === "ok" ? `Connected to ${t.ssid}. Everything works.` : `Connected to ${t.ssid}. It has no internet, but the phone page works.`;
}
// Starts a test and waits for its result
async function runTest(begin: Promise<Test>): Promise<{ good: boolean; text: string }> {
  try {
    const start = await begin;
    if (start.seq === undefined) return { good: false, text: start.msg || "The Pico didn't answer. Try again." };
    for (let k = 0; k < 60; k++) {
      await new Promise((r) => setTimeout(r, 1000));
      const t = await wifiResult();
      if (!t || t.state === "checking") continue;
      if (t.seq === start.seq) return { good: t.state === "ok" && t.reach === "ok", text: testText(t) };
      break;
    }
  } catch (e) { /* said below */ }
  return { good: false, text: "No result. Try again." };
}

function Result({ r }: { r: { good: boolean; text: string } }) {
  const color = r.good ? GREEN : RED;
  return <div style={{ margin: "6px 0", padding: "9px 12px", borderRadius: 8, fontSize: 13, lineHeight: 1.35, borderLeft: `3px solid ${color}`,
    background: `color-mix(in srgb, ${color} 14%, transparent)` }}>{r.text}</div>;
}

// Pick a network, type its password, connect. Saved only if it works.
function WifiModal({ closeModal, current }: { closeModal?: () => void; current: string }) {
  const [nets, setNets] = useState<Net[] | null>(null);   // null = still looking
  const [net, setNet] = useState<Net | null>(null);       // chosen; ssid "" = type the name
  const [name, setName] = useState("");
  const [password, setPassword] = useState("");
  const [busy, setBusy] = useState("");                   // name of the network being tried
  const [result, setResult] = useState<{ good: boolean; text: string } | null>(null);
  const alive = useRef(true);
  const look = async () => {
    setNets(null);
    for (let k = 0; k < 12 && alive.current; k++) {
      let r = null;
      try { r = await wifiNetworks(k === 0); } catch (e) { /* again */ }
      if (r && !r.scanning && (r.list.length > 0 || k > 3)) { if (alive.current) setNets(r.list); return; }
      await new Promise((x) => setTimeout(x, 1000));
    }
    if (alive.current) setNets([]);
  };
  useEffect(() => { look(); return () => { alive.current = false; }; }, []);

  const go = async (label: string, begin: () => Promise<Test>) => {
    setBusy(label);
    setResult(null);
    const r = await runTest(begin());
    if (!alive.current) { toaster.toast({ title: "Pico Wi-Fi", body: r.text }); return; }   // window closed meanwhile
    setBusy("");
    setResult(r);
  };
  const ssid = net?.ssid || name.trim();
  const pick = (n: Net) => {
    setResult(null);
    setPassword("");
    setNet(n);
    if (n.ssid && !n.lock) go(n.ssid, () => wifiJoin(n.ssid, ""));
  };
  const row: CSSProperties = { display: "flex", alignItems: "center", gap: 12, width: "100%", textAlign: "left", margin: "0 0 6px", padding: "10px 14px" };
  const grow: CSSProperties = { flex: 1, minWidth: 0, overflow: "hidden", textOverflow: "ellipsis", whiteSpace: "nowrap" };

  let body: ReactNode;
  if (busy) {
    body = <div style={{ textAlign: "center", padding: "30px 0" }}><Spinner style={{ width: 40 }} /><div style={{ marginTop: 14 }}>Connecting to {busy}…</div>
      <div style={{ color: MUTED, fontSize: 13, marginTop: 4 }}>Up to 30 seconds</div></div>;
  } else if (result?.good) {
    body = <><Result r={result} /><DialogButtonPrimary style={{ marginTop: 10 }} onClick={() => closeModal?.()}>Done</DialogButtonPrimary></>;
  } else if (net && (net.lock || !net.ssid)) {
    body = <>
      {result && <Result r={result} />}
      {!net.ssid && <TextField label="Network name" value={name} focusOnMount onChange={(e) => setName(e.target.value)} />}
      <TextField label={net.ssid ? `Password for ${net.ssid}` : "Password (empty if it has none)"} value={password} bIsPassword focusOnMount={!!net.ssid}
        onChange={(e) => setPassword(e.target.value)} />
      <Focusable style={{ display: "flex", gap: 10, marginTop: 14 }} flow-children="horizontal">
        <DialogButton onClick={() => { setNet(null); setResult(null); }}>Back</DialogButton>
        <DialogButtonPrimary disabled={!ssid || (net.lock ? password.length < 8 : password.length > 0 && password.length < 8)}
          onClick={() => go(ssid, () => wifiJoin(ssid, password))}>Connect</DialogButtonPrimary>
      </Focusable>
    </>;
  } else {
    body = <>
      {result && <Result r={result} />}
      <DialogButton style={row} onClick={() => go("this console's Wi-Fi", () => wifiTest(true))}>
        <FaGamepad /><span style={grow}>Same Wi-Fi as this console</span><span style={{ fontSize: 12, opacity: .7 }}>no password needed</span>
      </DialogButton>
      <div style={{ color: MUTED, fontSize: 13, margin: "12px 2px 6px" }}>{nets === null ? "Looking for networks…" : nets.length ? "Or choose one" : "No networks found"}</div>
      {nets?.map((n) => <DialogButton key={n.ssid} style={row} onClick={() => pick(n)}>
        <Bars rssi={n.rssi} /><span style={grow}>{n.ssid}</span>
        {n.ssid === current && <span style={{ fontSize: 12, color: GREEN }}>used now</span>}{n.lock && <FaLock size={12} />}
      </DialogButton>)}
      {nets && <DialogButton style={row} onClick={() => pick({ ssid: "", rssi: 0, lock: false })}><FaWifi /><span style={grow}>Type a name…</span></DialogButton>}
      {nets && <DialogButton style={row} onClick={look}><FaClock /><span style={grow}>Search again</span></DialogButton>}
      <div style={{ color: MUTED, fontSize: 12, marginTop: 8 }}>The Pico sees only 2.4 GHz networks. Choose one your phone uses too.</div>
    </>;
  }
  return <ModalRoot closeModal={closeModal} onCancel={closeModal}>
    <DialogHeader>Wi-Fi for the phone page</DialogHeader>
    <DialogBody>{body}</DialogBody>
  </ModalRoot>;
}

// The whole panel while an update runs: how far, what is done, what comes next
const PHASES = ["Download", "Pico", "Pico restarts", "Console"];   // the Pico first: the console part reloads this panel
function UpdateScreen({ u }: { u: Update }) {
  const phase = u.phase ?? 0, percent = u.percent ?? 0;
  return (
    <PanelSection>
      <PanelSectionRow>
        <Focusable onActivate={() => {}} noFocusRing style={{ textAlign: "center", padding: "14px 0 4px" }}>
          <Spinner style={{ width: 44, height: 44 }} />
          <div style={{ fontSize: 18, fontWeight: 700, marginTop: 10 }}>Updating… {percent} %</div>
          <div style={{ height: 8, borderRadius: 4, background: "rgba(255,255,255,.15)", margin: "14px 0", overflow: "hidden" }}>
            <div style={{ width: percent + "%", height: "100%", borderRadius: 4, background: "#1a9fff", transition: "width 2s linear" }} />
          </div>
          <div style={{ textAlign: "left", margin: "0 auto", width: "fit-content" }}>
            {PHASES.map((name, i) => ({ name, i })).filter(({ i }) => !(i === 3 && u.console_part === false) && !((i === 1 || i === 2) && u.pico_part === false))
              .map(({ name, i }, n) => <div key={name} style={{ display: "flex", alignItems: "center", gap: 10, padding: "5px 0", opacity: i > phase ? 0.45 : 1 }}>
              <span style={{ width: 20, height: 20, borderRadius: "50%", flex: "none", display: "flex", alignItems: "center", justifyContent: "center", fontSize: 11,
                background: i < phase ? GREEN : i === phase ? "#1a9fff" : "rgba(255,255,255,.2)" }}>{i < phase ? <FaCheck /> : n + 1}</span>
              <span style={{ fontWeight: i === phase ? 700 : 400 }}>{name}</span>
            </div>)}
          </div>
          {phase >= 2 && <div style={{ fontSize: 13, lineHeight: 1.4, marginTop: 12, color: phase === 3 ? YELLOW : MUTED }}>{u.text}</div>}
          <div style={{ fontSize: 13, color: MUTED, marginTop: 8 }}>Don't turn the console off.</div>
        </Focusable>
      </PanelSectionRow>
    </PanelSection>
  );
}

// space between the blocks of the panel
const Gap = () => <div style={{ height: 14 }} />;

// Everything about updates in one place: what is installed, is there something newer, Update / Check, Stable or Testing
function UpdateSection({ u }: { u: Update }) {
  const [started, setStarted] = useState(false);
  const [failed, setFailed] = useState("");
  const [checking, setChecking] = useState(false);
  const [said, setSaid] = useState<{ ok: boolean; text: string } | null>(null);
  const busy = u.step === "busy" || started;
  useEffect(() => { if (u.step) setStarted(false); }, [u.step]);
  useEffect(() => { setSaid(null); }, [u.latest, u.channel]);
  const start = async () => {
    setStarted(true);
    setFailed("");
    let r = "The update didn't start. Try again.";
    try { r = await updateStart(); } catch (e) { /* said */ }
    if (r) { setStarted(false); setFailed(r); }
  };
  const check = async () => {
    setChecking(true);
    setSaid(null);
    let r = { ok: false, text: "The check didn't work. Try again." };
    try { r = await updateLook(); } catch (e) { /* said */ }
    setChecking(false);
    setSaid(r);
  };
  const error = failed || (u.step === "error" ? u.text : "") || (said && !said.ok ? said.text : "");
  const ready = u.step === "ready" || u.step === "done";
  const label = busy ? "Updating…" : u.step === "ready" ? "Almost done" : u.available ? `${u.latest} is available` : error ? "Didn't work"
    : u.step === "done" ? "Everything is up to date" : "Up to date";
  // what the update touches: only the Pico stops the controllers
  const parts = u.pico_part === false ? "Console only, about a minute. The controllers keep working; this panel reloads."
    : u.console_part === false ? "Pico only. Near the end your controllers stop for about 20 seconds, so save your game first."
    : "Console and Pico, about 3 minutes. Near the end your controllers stop for about 20 seconds, so save your game first.";
  const text = busy ? u.text || "One moment…" : error || (u.available ? parts : u.text || (said?.ok ? said.text : ""));
  return (
    <PanelSection title="Update">
      <PanelSectionRow>
        <Field focusable icon={<Badge color={error ? RED : u.available ? "#1a9fff" : ready || !u.step ? GREEN : "#1a9fff"}>
          {u.available || busy ? <FaDownload /> : <FaCheck />}</Badge>} label={label} description={text} />
      </PanelSectionRow>
      {!busy && <PanelSectionRow>
        {u.available
          ? <ButtonItem layout="below" bottomSeparator="none" onClick={start}>{failed || u.step === "error" ? "Try again" : "Update"}</ButtonItem>
          : <ButtonItem layout="below" bottomSeparator="none" disabled={checking} onClick={check}>{checking ? "Checking…" : "Check for updates"}</ButtonItem>}
      </PanelSectionRow>}
      {!busy && <PanelSectionRow>
        <DropdownItem label="Get" layout="below" rgOptions={CHANNELS} selectedOption={u.channel ?? "release"}
          description={u.channel === "dev" ? "Every change on the dev branch. For testing, may have bugs." : undefined}
          onChange={async (o) => {
            let ok = false;
            try { ok = await setChannel(o.data); } catch (e) { /* said below */ }
            toaster.toast({ title: "BC-250", body: !ok ? "Not saved. Try again." : o.data === "dev"
              ? "Testing: Update now follows the dev branch." : "Stable: releases only, from the next release on." });
          }} />
      </PanelSectionRow>}
    </PanelSection>
  );
}

function PhoneSection({ st, cfg, change }: { st: Status; cfg: Settings; change: (key: "wifi_mode", value: number) => void }) {
  const [testing, setTesting] = useState(false);
  const [result, setResult] = useState<{ good: boolean; text: string } | null>(null);
  const alive = useRef(true);
  useEffect(() => () => { alive.current = false; }, []);
  const test = async (copy: boolean) => {
    setTesting(true);
    setResult(null);
    const r = await runTest(wifiTest(copy));
    if (alive.current) { setTesting(false); setResult(r); } else toaster.toast({ title: "Pico Wi-Fi", body: r.text });   // the menu was closed
  };
  const w = st.wifi;
  const on = cfg.wifi_mode !== 3;
  const broken = !w.ssid || (w.last !== "" && w.last !== "ok");   // "" = not tried yet
  return (
    <PanelSection title="Phone page">
      <PanelSectionRow>
        <Field focusable icon={<Badge color={!on ? "#9aa0a6" : broken ? RED : GREEN}><FaMobileAlt /></Badge>}
          label={!on ? "Only while the console is on" : !w.ssid ? "Wi-Fi isn't set up" : broken ? "Wi-Fi doesn't work" : "Ready"}
          description={<div style={{ display: "flex", alignItems: "center", gap: 8 }}>
            {on && !broken && !!w.rssi && <Bars rssi={w.rssi} />}
            <span>{!on ? "Open bc250.local on your phone" : !w.ssid ? "Press the button below" : broken ? `${w.ssid}: ${w.last}` : `${w.ssid} · open bc250.local`}</span>
          </div>} />
      </PanelSectionRow>
      {on && <PanelSectionRow>
        <ButtonItem layout="below" bottomSeparator="none" disabled={testing} onClick={() => test(broken)}>
          {testing ? "One moment, up to 30 s…" : broken ? "Use this console's Wi-Fi" : "Test connection"}
        </ButtonItem>
      </PanelSectionRow>}
      {on && <PanelSectionRow>
        <ButtonItem layout="below" disabled={testing} onClick={() => showModal(<WifiModal current={w.ssid ?? ""} />)}>Choose another Wi-Fi</ButtonItem>
      </PanelSectionRow>}
      {result && <PanelSectionRow><Result r={result} /></PanelSectionRow>}
      <PanelSectionRow>
        <ToggleField label="Works when console is off" checked={on} onChange={(v) => change("wifi_mode", v ? 1 : 3)} />
      </PanelSectionRow>
    </PanelSection>
  );
}

function Content() {
  const [s, setS] = useState<State | null>(null);
  const [cfg, setCfg] = useState<Settings | null>(null);
  const [problem, setProblem] = useState("");
  const [updating, setUpdating] = useState<Update | null>(null);
  const updateSeen = useRef(0);   // when it last was under way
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
          // during an update the Pico and its service are gone for a while: that's no problem to report
          if (r.update?.step === "busy") { updateSeen.current = Date.now(); setUpdating(r.update); }
          else if (r.update || Date.now() - updateSeen.current > 40000) { updateSeen.current = 0; setUpdating(null); }
          if (r.status && !r.error) {
            misses.current = 0;
            setProblem("");
            setS(r);
            if (r.settings) { setCfg(r.settings); haveCfg = true; }
          } else if (++misses.current >= 2) {   // one miss is normal while USB re-plugs
            haveCfg = false;
            setProblem(r.error || "The Pico didn't answer. One moment.");
          }
        } catch (e) {
          if (alive && ++misses.current >= 2) setProblem("The plugin stopped. Restart the console.");
        }
      }
      if (alive) timer = window.setTimeout(tick, 2000);
    };
    tick();
    return () => { alive = false; window.clearTimeout(timer); };
  }, []);

  const change = async (key: "auto_off" | "sound" | "wifi_mode", value: number) => {
    const old = cfg;
    if (!old) return;
    busy.current = true;
    setCfg({ ...old, [key]: value } as Settings);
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

  if (updating) return <UpdateScreen u={updating} />;
  if (problem) {
    return <PanelSection><PanelSectionRow>
      <Field focusable icon={<Badge color={RED}><FaPowerOff /></Badge>} label="Not connected" description={problem} />
    </PanelSectionRow></PanelSection>;
  }
  if (!s?.status || !cfg) return <PanelSection><PanelSectionRow><Field label="Reading the Pico…" /></PanelSectionRow></PanelSection>;

  const st = s.status;
  const t = s.temps;
  const auto = options(AUTO_OFF);
  if (!auto.some((o) => o.data === cfg.auto_off)) auto.push({ data: cfg.auto_off, label: cfg.auto_off + " minutes" });
  const left = st.auto_off.in;

  return (
    <>
      <PanelSection>
        {t && <PanelSectionRow>
          <div style={{ display: "flex", gap: 6, padding: "4px 0 6px" }}>
            <Tile icon={<FaThermometerHalf />} value={t.gpu} unit="°C" hot={85} />
            <Tile icon={<FaMicrochip />} value={t.cpu} unit="°C" hot={90} />
            <Tile icon={<FaBolt />} value={t.watt} unit="W" />
          </div>
        </PanelSectionRow>}
        {(s.vram || s.ram_free != null) && <PanelSectionRow>
          <div style={{ display: "flex", gap: 6, padding: "0 0 6px" }}>
            {s.vram && <Tile icon={<FaMemory />} label="VRAM" value={s.vram.used.toFixed(1)} unit={`/ ${s.vram.total.toFixed(1)} GB`} />}
            {s.ram_free != null && <Tile icon={<FaMemory />} label="Free RAM" value={s.ram_free} unit="GB" low={0.7} />}
          </div>
        </PanelSectionRow>}
        {!!s.fans?.length && <PanelSectionRow>
          <div style={{ display: "flex", gap: 6, padding: "0 0 8px" }}>
            {s.fans.map((f) => <div key={f.name} style={{ flex: 1, minWidth: 0, display: "flex" }}><Tile icon={<FaFan />} label={f.name} value={f.rpm} unit="rpm" /></div>)}
          </div>
        </PanelSectionRow>}
        {cfg.auto_off > 0 && left >= 0 && <PanelSectionRow>
          <Field focusable icon={<Badge color={left <= 300 ? RED : YELLOW}><FaPowerOff /></Badge>}
            label={left <= 60 ? `Turns off in ${left} s` : `Turns off in ${Math.ceil(left / 60)} min`} description="Press any button to stay on" />
        </PanelSectionRow>}
      </PanelSection>

      <Gap />
      <PanelSection title="Controllers">
        {st.ctrls.length === 0 && <PanelSectionRow><Field icon={<Badge color="#9aa0a6"><FaGamepad /></Badge>} label="None yet" description="Pair one with the button below" /></PanelSectionRow>}
        {sorted(st.ctrls).map((c) => (
          <PanelSectionRow key={c.addr}>
            <Field focusable icon={<Badge color={c.conn ? GREEN : "#9aa0a6"}><FaGamepad /></Badge>} label={c.name}
              description={!c.conn ? "Not connected" : c.sig && c.sig < -80 ? "Connected · weak signal, move closer" : "Connected"}>
              <Battery c={c} />
            </Field>
          </PanelSectionRow>
        ))}
        <PanelSectionRow>
          <ButtonItem layout="below" disabled={st.pair.active}
            description={st.pair.active ? "Hold the pairing button on the new controller now." : undefined}
            onClick={() => run("pair", "Pairing didn't start. Try again.")}>
            {st.pair.active ? `Waiting… ${st.pair.left} s` : "Add a controller"}
          </ButtonItem>
        </PanelSectionRow>
      </PanelSection>

      <Gap />
      <PhoneSection st={st} cfg={cfg} change={change} />

      <Gap />
      <PanelSection title="Settings">
        <PanelSectionRow>
          <DropdownItem icon={<FaClock />} label="Turn off when not used" layout="below" rgOptions={auto} selectedOption={cfg.auto_off}
            onChange={(o) => change("auto_off", o.data)} />
        </PanelSectionRow>
        {cfg.buzzer.usable && <PanelSectionRow>
          <DropdownItem icon={<FaVolumeUp />} label="Beeps" layout="below" rgOptions={options(SOUND)} selectedOption={cfg.sound}
            onChange={async (o) => { await change("sound", o.data); if (o.data !== 2) action("beep"); }} />
        </PanelSectionRow>}
      </PanelSection>

      {s.update && <><Gap /><UpdateSection u={s.update} /></>}
      <PanelSection>
        <PanelSectionRow><div style={{ textAlign: "center", fontSize: 12, color: MUTED, padding: "8px 0" }}>
          {s.disk_free != null && <div>{s.disk_free} GB free on the disk</div>}
          {s.update?.console ? `Console ${s.update.console} · ` : ""}Pico {st.version}</div></PanelSectionRow>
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

// Sent by main.py: the panel may be closed, and the controllers are about to stop
function updateStep(step: string, text: string) {
  toaster.toast({
    title: step === "restart" ? "Controllers stop for 20 seconds" : step === "done" ? "Update finished" : "The update didn't work",
    body: step === "restart" ? "The Pico restarts. Then press the controller's middle button." : text,
    icon: <FaDownload />,
    duration: 10000,
    critical: step === "restart",
  });
}

// Sent by main.py: the Pico stopped answering (it restarts by itself), then it is back
function picoLost() {
  toaster.toast({ title: "Controllers stopped", body: "The Pico is restarting. Back in about 20 seconds.", icon: <Spinner style={{ width: 24, height: 24 }} />,
    duration: 20000, critical: true });
}
function picoBack() {
  toaster.toast({ title: "The Pico is back", body: "Press your controller's middle button.", icon: <FaGamepad />, duration: 15000, critical: true });
}

// Sent by main.py once after the console has started
function wifiProblem(problem: string) {
  toaster.toast({
    title: problem === "none" ? "The Pico has no Wi-Fi" : "The Pico can't join your Wi-Fi",
    body: "To fix it: ... button, plug icon, BC-250, \"Use this console's Wi-Fi\".",
    icon: <FaWifi />,
    duration: 10000,
  });
}

export default definePlugin(() => {
  addEventListener<[problem: string]>("wifi_problem", wifiProblem);
  addEventListener<[min: number]>("auto_off_warning", autoOffWarning);
  addEventListener<[step: string, text: string]>("update_step", updateStep);
  addEventListener("pico_lost", picoLost);
  addEventListener("pico_back", picoBack);
  return {
    name: "BC-250",
    content: <Content />,
    icon: <FaPowerOff />,
    onDismount() {
      removeEventListener<[step: string, text: string]>("update_step", updateStep);
      removeEventListener("pico_lost", picoLost);
      removeEventListener("pico_back", picoBack);
      removeEventListener<[min: number]>("auto_off_warning", autoOffWarning);
      removeEventListener<[problem: string]>("wifi_problem", wifiProblem);
    },
  };
});
