const manifest = {"name":"BC-250"};
const API_VERSION = 3;
const internalAPIConnection = window.__DECKY_SECRET_INTERNALS_DO_NOT_USE_OR_YOU_WILL_BE_FIRED_deckyLoaderAPIInit;
if (!internalAPIConnection) {
    throw new Error('[@decky/api]: Failed to connect to the loader as as the loader API was not initialized. This is likely a bug in Decky Loader.');
}
let api;
try {
    api = internalAPIConnection.connect(API_VERSION, manifest.name);
}
catch {
    api = internalAPIConnection.connect(1, manifest.name);
    console.warn(`[@decky/api] Requested API version ${API_VERSION} but the running loader only supports version 1. Some features may not work.`);
}
if (api._version != API_VERSION) {
    console.warn(`[@decky/api] Requested API version ${API_VERSION} but the running loader only supports version ${api._version}. Some features may not work.`);
}
const callable = api.callable;
const addEventListener = api.addEventListener;
const removeEventListener = api.removeEventListener;
const toaster = api.toaster;
const definePlugin = (fn) => {
    return (...args) => {
        return fn(...args);
    };
};

var DefaultContext = {
  color: undefined,
  size: undefined,
  className: undefined,
  style: undefined,
  attr: undefined
};
var IconContext = SP_REACT.createContext && /*#__PURE__*/SP_REACT.createContext(DefaultContext);

var _excluded = ["attr", "size", "title"];
function _objectWithoutProperties(e, t) { if (null == e) return {}; var o, r, i = _objectWithoutPropertiesLoose(e, t); if (Object.getOwnPropertySymbols) { var n = Object.getOwnPropertySymbols(e); for (r = 0; r < n.length; r++) o = n[r], -1 === t.indexOf(o) && {}.propertyIsEnumerable.call(e, o) && (i[o] = e[o]); } return i; }
function _objectWithoutPropertiesLoose(r, e) { if (null == r) return {}; var t = {}; for (var n in r) if ({}.hasOwnProperty.call(r, n)) { if (-1 !== e.indexOf(n)) continue; t[n] = r[n]; } return t; }
function _extends() { return _extends = Object.assign ? Object.assign.bind() : function (n) { for (var e = 1; e < arguments.length; e++) { var t = arguments[e]; for (var r in t) ({}).hasOwnProperty.call(t, r) && (n[r] = t[r]); } return n; }, _extends.apply(null, arguments); }
function ownKeys(e, r) { var t = Object.keys(e); if (Object.getOwnPropertySymbols) { var o = Object.getOwnPropertySymbols(e); r && (o = o.filter(function (r) { return Object.getOwnPropertyDescriptor(e, r).enumerable; })), t.push.apply(t, o); } return t; }
function _objectSpread(e) { for (var r = 1; r < arguments.length; r++) { var t = null != arguments[r] ? arguments[r] : {}; r % 2 ? ownKeys(Object(t), true).forEach(function (r) { _defineProperty(e, r, t[r]); }) : Object.getOwnPropertyDescriptors ? Object.defineProperties(e, Object.getOwnPropertyDescriptors(t)) : ownKeys(Object(t)).forEach(function (r) { Object.defineProperty(e, r, Object.getOwnPropertyDescriptor(t, r)); }); } return e; }
function _defineProperty(e, r, t) { return (r = _toPropertyKey(r)) in e ? Object.defineProperty(e, r, { value: t, enumerable: true, configurable: true, writable: true }) : e[r] = t, e; }
function _toPropertyKey(t) { var i = _toPrimitive(t, "string"); return "symbol" == typeof i ? i : i + ""; }
function _toPrimitive(t, r) { if ("object" != typeof t || !t) return t; var e = t[Symbol.toPrimitive]; if (void 0 !== e) { var i = e.call(t, r); if ("object" != typeof i) return i; throw new TypeError("@@toPrimitive must return a primitive value."); } return ("string" === r ? String : Number)(t); }
function Tree2Element(tree) {
  return tree && tree.map((node, i) => /*#__PURE__*/SP_REACT.createElement(node.tag, _objectSpread({
    key: i
  }, node.attr), Tree2Element(node.child)));
}
function GenIcon(data) {
  return props => /*#__PURE__*/SP_REACT.createElement(IconBase, _extends({
    attr: _objectSpread({}, data.attr)
  }, props), Tree2Element(data.child));
}
function IconBase(props) {
  var elem = conf => {
    var attr = props.attr,
      size = props.size,
      title = props.title,
      svgProps = _objectWithoutProperties(props, _excluded);
    var computedSize = size || conf.size || "1em";
    var className;
    if (conf.className) className = conf.className;
    if (props.className) className = (className ? className + " " : "") + props.className;
    return /*#__PURE__*/SP_REACT.createElement("svg", _extends({
      stroke: "currentColor",
      fill: "currentColor",
      strokeWidth: "0"
    }, conf.attr, attr, svgProps, {
      className: className,
      style: _objectSpread(_objectSpread({
        color: props.color || conf.color
      }, conf.style), props.style),
      height: computedSize,
      width: computedSize,
      xmlns: "http://www.w3.org/2000/svg"
    }), title && /*#__PURE__*/SP_REACT.createElement("title", null, title), props.children);
  };
  return IconContext !== undefined ? /*#__PURE__*/SP_REACT.createElement(IconContext.Consumer, null, conf => elem(conf)) : elem(DefaultContext);
}

// THIS FILE IS AUTO GENERATED
function FaPowerOff (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M400 54.1c63 45 104 118.6 104 201.9 0 136.8-110.8 247.7-247.5 248C120 504.3 8.2 393 8 256.4 7.9 173.1 48.9 99.3 111.8 54.2c11.7-8.3 28-4.8 35 7.7L162.6 90c5.9 10.5 3.1 23.8-6.6 31-41.5 30.8-68 79.6-68 134.9-.1 92.3 74.5 168.1 168 168.1 91.6 0 168.6-74.2 168-169.1-.3-51.8-24.7-101.8-68.1-134-9.7-7.2-12.4-20.5-6.5-30.9l15.8-28.1c7-12.4 23.2-16.1 34.8-7.8zM296 264V24c0-13.3-10.7-24-24-24h-32c-13.3 0-24 10.7-24 24v240c0 13.3 10.7 24 24 24h32c13.3 0 24-10.7 24-24z"},"child":[]}]})(props);
}function FaPlug (props) {
  return GenIcon({"attr":{"viewBox":"0 0 384 512"},"child":[{"tag":"path","attr":{"d":"M320,32a32,32,0,0,0-64,0v96h64Zm48,128H16A16,16,0,0,0,0,176v32a16,16,0,0,0,16,16H32v32A160.07,160.07,0,0,0,160,412.8V512h64V412.8A160.07,160.07,0,0,0,352,256V224h16a16,16,0,0,0,16-16V176A16,16,0,0,0,368,160ZM128,32a32,32,0,0,0-64,0v96h64Z"},"child":[]}]})(props);
}function FaBatteryThreeQuarters (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M544 160v64h32v64h-32v64H64V160h480m16-64H48c-26.51 0-48 21.49-48 48v224c0 26.51 21.49 48 48 48h512c26.51 0 48-21.49 48-48v-16h8c13.255 0 24-10.745 24-24V184c0-13.255-10.745-24-24-24h-8v-16c0-26.51-21.49-48-48-48zm-144 96H96v128h320V192z"},"child":[]}]})(props);
}function FaBatteryQuarter (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M544 160v64h32v64h-32v64H64V160h480m16-64H48c-26.51 0-48 21.49-48 48v224c0 26.51 21.49 48 48 48h512c26.51 0 48-21.49 48-48v-16h8c13.255 0 24-10.745 24-24V184c0-13.255-10.745-24-24-24h-8v-16c0-26.51-21.49-48-48-48zm-336 96H96v128h128V192z"},"child":[]}]})(props);
}function FaBatteryHalf (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M544 160v64h32v64h-32v64H64V160h480m16-64H48c-26.51 0-48 21.49-48 48v224c0 26.51 21.49 48 48 48h512c26.51 0 48-21.49 48-48v-16h8c13.255 0 24-10.745 24-24V184c0-13.255-10.745-24-24-24h-8v-16c0-26.51-21.49-48-48-48zm-240 96H96v128h224V192z"},"child":[]}]})(props);
}function FaBatteryFull (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M544 160v64h32v64h-32v64H64V160h480m16-64H48c-26.51 0-48 21.49-48 48v224c0 26.51 21.49 48 48 48h512c26.51 0 48-21.49 48-48v-16h8c13.255 0 24-10.745 24-24V184c0-13.255-10.745-24-24-24h-8v-16c0-26.51-21.49-48-48-48zm-48 96H96v128h416V192z"},"child":[]}]})(props);
}function FaBatteryEmpty (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M544 160v64h32v64h-32v64H64V160h480m16-64H48c-26.51 0-48 21.49-48 48v224c0 26.51 21.49 48 48 48h512c26.51 0 48-21.49 48-48v-16h8c13.255 0 24-10.745 24-24V184c0-13.255-10.745-24-24-24h-8v-16c0-26.51-21.49-48-48-48z"},"child":[]}]})(props);
}

const getState = callable("get_state");
const setSetting = callable("set_setting");
const action = callable("action");
const AUTO_OFF = [[0, "Never"], [15, "15 minutes"], [30, "30 minutes"], [60, "1 hour"], [120, "2 hours"], [180, "3 hours"]];
const SOUND = [[0, "Loud"], [3, "Medium"], [1, "Quiet"], [2, "Off"]];
const WIFI = [[1, "While the console is off"], [0, "Always"], [2, "Only when I turn it on"], [3, "Never"]];
const options = (list) => list.map(([data, label]) => ({ data, label }));
const LEVEL = { full: 100, medium: 70, low: 40, critical: 10 };
// Faded = level from when it was last connected, red = 20 % or less
function BatteryIcon({ c }) {
    if (c.conn && c.usb)
        return window.SP_REACT.createElement(FaPlug, null);
    const old = !c.conn || (!c.lvl && c.bat < 0);
    const p = old ? LEVEL[c.last_lvl ?? ""] ?? c.last ?? -1 : LEVEL[c.lvl] ?? c.bat;
    if (p < 0)
        return null;
    const Icon = p > 85 ? FaBatteryFull : p > 60 ? FaBatteryThreeQuarters : p > 35 ? FaBatteryHalf : p > 10 ? FaBatteryQuarter : FaBatteryEmpty;
    return window.SP_REACT.createElement(Icon, { size: "1.4em", color: p <= 20 ? "#f28b82" : undefined, opacity: old ? 0.5 : 1 });
}
// Connected first, then by name
const sorted = (list) => [...list].sort((a, b) => Number(b.conn) - Number(a.conn) || a.name.localeCompare(b.name) || (a.addr < b.addr ? -1 : 1));
function battery(c) {
    const last = c.last !== undefined && c.last >= 0 ? "last: " + (c.last_lvl || c.last + " %") : "";
    if (!c.conn)
        return "not connected" + (last && " · " + last);
    const parts = [];
    if (c.usb)
        parts.push("cable");
    else if (c.lvl)
        parts.push("battery " + c.lvl);
    else if (c.bat >= 0)
        parts.push(c.bat + " %");
    else if (last)
        parts.push(last);
    if (c.chg)
        parts.push("charging");
    if (c.sig)
        parts.push("signal " + (c.sig >= -70 ? "good" : c.sig >= -80 ? "fair" : "weak") + " (" + c.sig + " dBm)");
    return parts.join(" · ") || "connected";
}
function Content() {
    const [s, setS] = SP_REACT.useState(null);
    const [cfg, setCfg] = SP_REACT.useState(null);
    const [problem, setProblem] = SP_REACT.useState("");
    const misses = SP_REACT.useRef(0);
    const busy = SP_REACT.useRef(false);
    SP_REACT.useEffect(() => {
        let alive = true;
        let timer;
        let haveCfg = false;
        const tick = async () => {
            if (!busy.current) {
                try {
                    const r = await getState(!haveCfg);
                    if (!alive)
                        return;
                    if (r.status && !r.error) {
                        misses.current = 0;
                        setProblem("");
                        setS(r);
                        if (r.settings) {
                            setCfg(r.settings);
                            haveCfg = true;
                        }
                    }
                    else if (++misses.current >= 2) { // one miss is normal while USB re-plugs
                        haveCfg = false;
                        setProblem(r.error || "no_answer");
                    }
                }
                catch (e) {
                    if (alive && ++misses.current >= 2)
                        setProblem("backend");
                }
            }
            if (alive)
                timer = window.setTimeout(tick, 2000);
        };
        tick();
        return () => { alive = false; window.clearTimeout(timer); };
    }, []);
    const change = async (key, value) => {
        const old = cfg;
        if (!old)
            return;
        busy.current = true;
        setCfg({ ...old, [key]: key === "ha_on" ? value === 1 : value });
        let ok = false;
        try {
            ok = await setSetting(key, value);
        }
        catch (e) { /* shown below */ }
        busy.current = false;
        if (!ok) {
            setCfg(old);
            toaster.toast({ title: "BC-250", body: "Not saved: the Pico didn't answer. Try again." });
        }
    };
    const run = async (name, failed) => {
        let ok = false;
        try {
            ok = await action(name);
        }
        catch (e) { /* shown below */ }
        if (!ok)
            toaster.toast({ title: "BC-250", body: failed });
    };
    if (problem) {
        const text = {
            no_port: "The Pico's USB port (/dev/bc250) isn't there. Check the USB cable, and run steamos/install.sh once.",
            no_answer: "The Pico doesn't answer. This panel needs firmware v12.2 or newer.",
            backend: "The plugin's background part isn't running. Restart the console.",
        };
        return window.SP_REACT.createElement(DFL.PanelSection, { title: "Not connected" },
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { description: text[problem] ?? problem })));
    }
    if (!s?.status || !cfg)
        return window.SP_REACT.createElement(DFL.PanelSection, null,
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { label: "Reading the Pico\u2026" })));
    const st = s.status;
    const t = s.temps;
    const auto = options(AUTO_OFF);
    if (!auto.some((o) => o.data === cfg.auto_off))
        auto.push({ data: cfg.auto_off, label: cfg.auto_off + " minutes" });
    const left = st.auto_off.in;
    const ha = cfg.mqtt_host !== "";
    return (window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
        cfg.auto_off > 0 && left >= 0 && window.SP_REACT.createElement(DFL.PanelSection, null,
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { label: left <= 60 ? `Turns off in ${left} s` : `Turns off in ${Math.ceil(left / 60)} min`, description: "if not used. Any controller button starts the time over.", focusable: true },
                    window.SP_REACT.createElement(FaPowerOff, null)))),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Controllers" },
            st.ctrls.length === 0 && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { label: "None paired yet" })),
            sorted(st.ctrls).map((c) => (window.SP_REACT.createElement(DFL.PanelSectionRow, { key: c.addr },
                window.SP_REACT.createElement(DFL.Field, { label: c.name, description: battery(c), focusable: true },
                    window.SP_REACT.createElement(BatteryIcon, { c: c }))))),
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", disabled: st.pair.active, description: st.pair.active ? "Put the new controller in pairing mode now." : undefined, onClick: () => run("pair", "Pairing didn't start. Try again.") }, st.pair.active ? `Waiting for a controller… ${st.pair.left} s` : "Pair a new controller"))),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Power" },
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.DropdownItem, { label: "Turn off when not used", rgOptions: auto, selectedOption: cfg.auto_off, onChange: (o) => change("auto_off", o.data) }))),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Sounds" },
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.DropdownItem, { label: "Buzzer", rgOptions: options(SOUND), selectedOption: cfg.sound, disabled: !cfg.buzzer.usable, description: cfg.buzzer.usable ? undefined : "No buzzer connected", onChange: (o) => change("sound", o.data) })),
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", disabled: !cfg.buzzer.usable || cfg.sound === 2, onClick: () => run("beep", "No sound: the Pico didn't play it.") }, "Test"))),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Pico Wi-Fi" },
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.DropdownItem, { label: "Wi-Fi is on", rgOptions: options(WIFI), selectedOption: cfg.wifi_mode, description: "For the phone page. It shares the radio with the controllers.", onChange: (o) => change("wifi_mode", o.data) })),
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", onClick: () => run(st.wifi.on ? "wifi off" : "wifi on", "The Pico didn't answer. Try again.") }, st.wifi.on ? "Turn off now" : "Turn on for 30 minutes")),
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.ToggleField, { label: "Home Assistant", checked: cfg.ha_on, disabled: !ha, description: ha ? undefined : "Set the broker on the phone page first", onChange: (v) => change("ha_on", v ? 1 : 0) }))),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Info" },
            t && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { label: "Temperatures", focusable: true, description: `GPU ${t.gpu ?? "–"} °C · CPU ${t.cpu ?? "–"} °C · ${t.watt ?? "–"} W · fans ${t.front ?? "–"} / ${t.back ?? "–"} rpm` })),
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { label: "Pico firmware", description: st.version, focusable: true })))));
}
// Sent by main.py 10, 5 and 1 min before the Pico turns the console off
function autoOffWarning(min) {
    toaster.toast({
        title: `Turning off in ${min} ${min === 1 ? "minute" : "minutes"}`,
        body: "Press any controller button to stay on.",
        icon: window.SP_REACT.createElement(FaPowerOff, null),
        duration: min === 1 ? 20000 : 10000,
        critical: min === 1,
    });
}
var index = definePlugin(() => {
    addEventListener("auto_off_warning", autoOffWarning);
    return {
        name: "BC-250",
        content: window.SP_REACT.createElement(Content, null),
        icon: window.SP_REACT.createElement(FaPowerOff, null),
        onDismount() { removeEventListener("auto_off_warning", autoOffWarning); },
    };
});

export { index as default };
