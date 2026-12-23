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
function FaWifi (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M634.91 154.88C457.74-8.99 182.19-8.93 5.09 154.88c-6.66 6.16-6.79 16.59-.35 22.98l34.24 33.97c6.14 6.1 16.02 6.23 22.4.38 145.92-133.68 371.3-133.71 517.25 0 6.38 5.85 16.26 5.71 22.4-.38l34.24-33.97c6.43-6.39 6.3-16.82-.36-22.98zM320 352c-35.35 0-64 28.65-64 64s28.65 64 64 64 64-28.65 64-64-28.65-64-64-64zm202.67-83.59c-115.26-101.93-290.21-101.82-405.34 0-6.9 6.1-7.12 16.69-.57 23.15l34.44 33.99c6 5.92 15.66 6.32 22.05.8 83.95-72.57 209.74-72.41 293.49 0 6.39 5.52 16.05 5.13 22.05-.8l34.44-33.99c6.56-6.46 6.33-17.06-.56-23.15z"},"child":[]}]})(props);
}function FaVolumeUp (props) {
  return GenIcon({"attr":{"viewBox":"0 0 576 512"},"child":[{"tag":"path","attr":{"d":"M215.03 71.05L126.06 160H24c-13.26 0-24 10.74-24 24v144c0 13.25 10.74 24 24 24h102.06l88.97 88.95c15.03 15.03 40.97 4.47 40.97-16.97V88.02c0-21.46-25.96-31.98-40.97-16.97zm233.32-51.08c-11.17-7.33-26.18-4.24-33.51 6.95-7.34 11.17-4.22 26.18 6.95 33.51 66.27 43.49 105.82 116.6 105.82 195.58 0 78.98-39.55 152.09-105.82 195.58-11.17 7.32-14.29 22.34-6.95 33.5 7.04 10.71 21.93 14.56 33.51 6.95C528.27 439.58 576 351.33 576 256S528.27 72.43 448.35 19.97zM480 256c0-63.53-32.06-121.94-85.77-156.24-11.19-7.14-26.03-3.82-33.12 7.46s-3.78 26.21 7.41 33.36C408.27 165.97 432 209.11 432 256s-23.73 90.03-63.48 115.42c-11.19 7.14-14.5 22.07-7.41 33.36 6.51 10.36 21.12 15.14 33.12 7.46C447.94 377.94 480 319.54 480 256zm-141.77-76.87c-11.58-6.33-26.19-2.16-32.61 9.45-6.39 11.61-2.16 26.2 9.45 32.61C327.98 228.28 336 241.63 336 256c0 14.38-8.02 27.72-20.92 34.81-11.61 6.41-15.84 21-9.45 32.61 6.43 11.66 21.05 15.8 32.61 9.45 28.23-15.55 45.77-45 45.77-76.88s-17.54-61.32-45.78-76.86z"},"child":[]}]})(props);
}function FaThermometerHalf (props) {
  return GenIcon({"attr":{"viewBox":"0 0 256 512"},"child":[{"tag":"path","attr":{"d":"M192 384c0 35.346-28.654 64-64 64s-64-28.654-64-64c0-23.685 12.876-44.349 32-55.417V224c0-17.673 14.327-32 32-32s32 14.327 32 32v104.583c19.124 11.068 32 31.732 32 55.417zm32-84.653c19.912 22.563 32 52.194 32 84.653 0 70.696-57.303 128-128 128-.299 0-.609-.001-.909-.003C56.789 511.509-.357 453.636.002 383.333.166 351.135 12.225 321.755 32 299.347V96c0-53.019 42.981-96 96-96s96 42.981 96 96v203.347zM208 384c0-34.339-19.37-52.19-32-66.502V96c0-26.467-21.533-48-48-48S80 69.533 80 96v221.498c-12.732 14.428-31.825 32.1-31.999 66.08-.224 43.876 35.563 80.116 79.423 80.42L128 464c44.112 0 80-35.888 80-80z"},"child":[]}]})(props);
}function FaPowerOff (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M400 54.1c63 45 104 118.6 104 201.9 0 136.8-110.8 247.7-247.5 248C120 504.3 8.2 393 8 256.4 7.9 173.1 48.9 99.3 111.8 54.2c11.7-8.3 28-4.8 35 7.7L162.6 90c5.9 10.5 3.1 23.8-6.6 31-41.5 30.8-68 79.6-68 134.9-.1 92.3 74.5 168.1 168 168.1 91.6 0 168.6-74.2 168-169.1-.3-51.8-24.7-101.8-68.1-134-9.7-7.2-12.4-20.5-6.5-30.9l15.8-28.1c7-12.4 23.2-16.1 34.8-7.8zM296 264V24c0-13.3-10.7-24-24-24h-32c-13.3 0-24 10.7-24 24v240c0 13.3 10.7 24 24 24h32c13.3 0 24-10.7 24-24z"},"child":[]}]})(props);
}function FaPlug (props) {
  return GenIcon({"attr":{"viewBox":"0 0 384 512"},"child":[{"tag":"path","attr":{"d":"M320,32a32,32,0,0,0-64,0v96h64Zm48,128H16A16,16,0,0,0,0,176v32a16,16,0,0,0,16,16H32v32A160.07,160.07,0,0,0,160,412.8V512h64V412.8A160.07,160.07,0,0,0,352,256V224h16a16,16,0,0,0,16-16V176A16,16,0,0,0,368,160ZM128,32a32,32,0,0,0-64,0v96h64Z"},"child":[]}]})(props);
}function FaMobileAlt (props) {
  return GenIcon({"attr":{"viewBox":"0 0 320 512"},"child":[{"tag":"path","attr":{"d":"M272 0H48C21.5 0 0 21.5 0 48v416c0 26.5 21.5 48 48 48h224c26.5 0 48-21.5 48-48V48c0-26.5-21.5-48-48-48zM160 480c-17.7 0-32-14.3-32-32s14.3-32 32-32 32 14.3 32 32-14.3 32-32 32zm112-108c0 6.6-5.4 12-12 12H60c-6.6 0-12-5.4-12-12V60c0-6.6 5.4-12 12-12h200c6.6 0 12 5.4 12 12v312z"},"child":[]}]})(props);
}function FaMicrochip (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M416 48v416c0 26.51-21.49 48-48 48H144c-26.51 0-48-21.49-48-48V48c0-26.51 21.49-48 48-48h224c26.51 0 48 21.49 48 48zm96 58v12a6 6 0 0 1-6 6h-18v6a6 6 0 0 1-6 6h-42V88h42a6 6 0 0 1 6 6v6h18a6 6 0 0 1 6 6zm0 96v12a6 6 0 0 1-6 6h-18v6a6 6 0 0 1-6 6h-42v-48h42a6 6 0 0 1 6 6v6h18a6 6 0 0 1 6 6zm0 96v12a6 6 0 0 1-6 6h-18v6a6 6 0 0 1-6 6h-42v-48h42a6 6 0 0 1 6 6v6h18a6 6 0 0 1 6 6zm0 96v12a6 6 0 0 1-6 6h-18v6a6 6 0 0 1-6 6h-42v-48h42a6 6 0 0 1 6 6v6h18a6 6 0 0 1 6 6zM30 376h42v48H30a6 6 0 0 1-6-6v-6H6a6 6 0 0 1-6-6v-12a6 6 0 0 1 6-6h18v-6a6 6 0 0 1 6-6zm0-96h42v48H30a6 6 0 0 1-6-6v-6H6a6 6 0 0 1-6-6v-12a6 6 0 0 1 6-6h18v-6a6 6 0 0 1 6-6zm0-96h42v48H30a6 6 0 0 1-6-6v-6H6a6 6 0 0 1-6-6v-12a6 6 0 0 1 6-6h18v-6a6 6 0 0 1 6-6zm0-96h42v48H30a6 6 0 0 1-6-6v-6H6a6 6 0 0 1-6-6v-12a6 6 0 0 1 6-6h18v-6a6 6 0 0 1 6-6z"},"child":[]}]})(props);
}function FaMemory (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M640 130.94V96c0-17.67-14.33-32-32-32H32C14.33 64 0 78.33 0 96v34.94c18.6 6.61 32 24.19 32 45.06s-13.4 38.45-32 45.06V320h640v-98.94c-18.6-6.61-32-24.19-32-45.06s13.4-38.45 32-45.06zM224 256h-64V128h64v128zm128 0h-64V128h64v128zm128 0h-64V128h64v128zM0 448h64v-26.67c0-8.84 7.16-16 16-16s16 7.16 16 16V448h128v-26.67c0-8.84 7.16-16 16-16s16 7.16 16 16V448h128v-26.67c0-8.84 7.16-16 16-16s16 7.16 16 16V448h128v-26.67c0-8.84 7.16-16 16-16s16 7.16 16 16V448h64v-96H0v96z"},"child":[]}]})(props);
}function FaLock (props) {
  return GenIcon({"attr":{"viewBox":"0 0 448 512"},"child":[{"tag":"path","attr":{"d":"M400 224h-24v-72C376 68.2 307.8 0 224 0S72 68.2 72 152v72H48c-26.5 0-48 21.5-48 48v192c0 26.5 21.5 48 48 48h352c26.5 0 48-21.5 48-48V272c0-26.5-21.5-48-48-48zm-104 0H152v-72c0-39.7 32.3-72 72-72s72 32.3 72 72v72z"},"child":[]}]})(props);
}function FaGamepad (props) {
  return GenIcon({"attr":{"viewBox":"0 0 640 512"},"child":[{"tag":"path","attr":{"d":"M480.07 96H160a160 160 0 1 0 114.24 272h91.52A160 160 0 1 0 480.07 96zM248 268a12 12 0 0 1-12 12h-52v52a12 12 0 0 1-12 12h-24a12 12 0 0 1-12-12v-52H84a12 12 0 0 1-12-12v-24a12 12 0 0 1 12-12h52v-52a12 12 0 0 1 12-12h24a12 12 0 0 1 12 12v52h52a12 12 0 0 1 12 12zm216 76a40 40 0 1 1 40-40 40 40 0 0 1-40 40zm64-96a40 40 0 1 1 40-40 40 40 0 0 1-40 40z"},"child":[]}]})(props);
}function FaFan (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M352.57 128c-28.09 0-54.09 4.52-77.06 12.86l12.41-123.11C289 7.31 279.81-1.18 269.33.13 189.63 10.13 128 77.64 128 159.43c0 28.09 4.52 54.09 12.86 77.06L17.75 224.08C7.31 223-1.18 232.19.13 242.67c10 79.7 77.51 141.33 159.3 141.33 28.09 0 54.09-4.52 77.06-12.86l-12.41 123.11c-1.05 10.43 8.11 18.93 18.59 17.62 79.7-10 141.33-77.51 141.33-159.3 0-28.09-4.52-54.09-12.86-77.06l123.11 12.41c10.44 1.05 18.93-8.11 17.62-18.59-10-79.7-77.51-141.33-159.3-141.33zM256 288a32 32 0 1 1 32-32 32 32 0 0 1-32 32z"},"child":[]}]})(props);
}function FaDownload (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M216 0h80c13.3 0 24 10.7 24 24v168h87.7c17.8 0 26.7 21.5 14.1 34.1L269.7 378.3c-7.5 7.5-19.8 7.5-27.3 0L90.1 226.1c-12.6-12.6-3.7-34.1 14.1-34.1H192V24c0-13.3 10.7-24 24-24zm296 376v112c0 13.3-10.7 24-24 24H24c-13.3 0-24-10.7-24-24V376c0-13.3 10.7-24 24-24h146.7l49 49c20.1 20.1 52.5 20.1 72.6 0l49-49H488c13.3 0 24 10.7 24 24zm-124 88c0-11-9-20-20-20s-20 9-20 20 9 20 20 20 20-9 20-20zm64 0c0-11-9-20-20-20s-20 9-20 20 9 20 20 20 20-9 20-20z"},"child":[]}]})(props);
}function FaClock (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M256,8C119,8,8,119,8,256S119,504,256,504,504,393,504,256,393,8,256,8Zm92.49,313h0l-20,25a16,16,0,0,1-22.49,2.5h0l-67-49.72a40,40,0,0,1-15-31.23V112a16,16,0,0,1,16-16h32a16,16,0,0,1,16,16V256l58,42.5A16,16,0,0,1,348.49,321Z"},"child":[]}]})(props);
}function FaCheck (props) {
  return GenIcon({"attr":{"viewBox":"0 0 512 512"},"child":[{"tag":"path","attr":{"d":"M173.898 439.404l-166.4-166.4c-9.997-9.997-9.997-26.206 0-36.204l36.203-36.204c9.997-9.998 26.207-9.998 36.204 0L192 312.69 432.095 72.596c9.997-9.997 26.207-9.997 36.204 0l36.203 36.204c9.997 9.997 9.997 26.206 0 36.204l-294.4 294.401c-9.998 9.997-26.207 9.997-36.204-.001z"},"child":[]}]})(props);
}function FaBolt (props) {
  return GenIcon({"attr":{"viewBox":"0 0 320 512"},"child":[{"tag":"path","attr":{"d":"M296 160H180.6l42.6-129.8C227.2 15 215.7 0 200 0H56C44 0 33.8 8.9 32.2 20.8l-32 240C-1.7 275.2 9.5 288 24 288h118.7L96.6 482.5c-3.6 15.2 8 29.5 23.3 29.5 8.4 0 16.4-4.4 20.8-12l176-304c9.3-15.9-2.2-36-20.7-36z"},"child":[]}]})(props);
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
const updateStart = callable("update_start");
const updateLook = callable("update_look");
const setChannel = callable("set_channel");
const CHANNELS = [{ data: "release", label: "Stable versions" }, { data: "dev", label: "Test versions (dev branch)" }];
const action = callable("action");
const wifiTest = callable("wifi_test");
const wifiJoin = callable("wifi_join");
const wifiNetworks = callable("wifi_networks");
const wifiResult = callable("wifi_result");
const AUTO_OFF = [[0, "Never"], [15, "15 minutes"], [30, "30 minutes"], [60, "1 hour"], [120, "2 hours"], [180, "3 hours"]];
const SOUND = [[0, "Loud"], [3, "Medium"], [1, "Quiet"], [2, "Off"]];
const options = (list) => list.map(([data, label]) => ({ data, label }));
const LEVEL = { full: 100, medium: 70, low: 40, critical: 10 };
const GREEN = "#59bf40", RED = "#f2665a", YELLOW = "#f5b942", MUTED = "rgba(255,255,255,.55)";
// Round coloured icon in front of a line
function Badge({ color, children }) {
    return window.SP_REACT.createElement("div", { style: { width: 34, height: 34, borderRadius: "50%", flex: "none", display: "flex", alignItems: "center", justifyContent: "center",
            fontSize: 17, color, background: `color-mix(in srgb, ${color} 18%, transparent)` } }, children);
}
// Battery icon and level. Faded = from when it was last connected, red = 20 % or less
function Battery({ c }) {
    const old = !c.conn || (!c.lvl && c.bat < 0);
    const p = c.conn && c.usb ? 100 : old ? LEVEL[c.last_lvl ?? ""] ?? c.last ?? -1 : LEVEL[c.lvl] ?? c.bat;
    if (p < 0)
        return null;
    const color = p <= 20 ? RED : p <= 40 ? YELLOW : GREEN;
    const Icon = c.conn && c.usb ? FaPlug : p > 85 ? FaBatteryFull : p > 60 ? FaBatteryThreeQuarters : p > 35 ? FaBatteryHalf : p > 10 ? FaBatteryQuarter : FaBatteryEmpty;
    return window.SP_REACT.createElement("div", { style: { display: "flex", alignItems: "center", gap: 7, opacity: old ? 0.5 : 1, whiteSpace: "nowrap" } },
        window.SP_REACT.createElement(Icon, { size: "1.6em", color: color }),
        window.SP_REACT.createElement("span", null, c.conn && c.usb ? "Cable" : window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
            c.chg && window.SP_REACT.createElement(FaBolt, { size: ".8em" }),
            " ",
            p,
            " %")));
}
// Connected first, then by name
const sorted = (list) => [...list].sort((a, b) => Number(b.conn) - Number(a.conn) || a.name.localeCompare(b.name) || (a.addr < b.addr ? -1 : 1));
// hot: red from this value up; low: red below this value (yellow comes a bit earlier)
function Tile({ icon, value, unit, hot, low, label }) {
    const color = typeof value !== "number" ? undefined
        : hot ? (value >= hot ? RED : value >= hot - 10 ? YELLOW : undefined)
            : low ? (value < low ? RED : value < low + 0.5 ? YELLOW : undefined) : undefined;
    return window.SP_REACT.createElement("div", { style: { flex: 1, minWidth: 0, textAlign: "center", padding: "9px 2px 8px", borderRadius: 8, background: "rgba(255,255,255,.07)" } },
        window.SP_REACT.createElement("div", { style: { fontSize: 14, color: MUTED, height: 18, whiteSpace: "nowrap", overflow: "hidden", textOverflow: "ellipsis" } },
            icon,
            label && window.SP_REACT.createElement("span", { style: { fontSize: 11 } },
                " ",
                label)),
        window.SP_REACT.createElement("div", { style: { fontSize: 17, fontWeight: 700, color, whiteSpace: "nowrap" } },
            low && typeof value === "number" ? value.toFixed(1) : value ?? "–",
            window.SP_REACT.createElement("span", { style: { fontSize: 11, fontWeight: 400, color: MUTED } },
                " ",
                unit)));
}
// Four bars, as on the phone page
function Bars({ rssi }) {
    const n = rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : 1;
    return window.SP_REACT.createElement("svg", { viewBox: "0 0 16 12", width: "20", style: { flex: "none" }, fill: "currentColor" }, [0, 1, 2, 3].map((i) => window.SP_REACT.createElement("rect", { key: i, x: i * 4, y: 9 - i * 3, width: 3, height: 3 + i * 3, rx: 1, opacity: i < n ? 1 : 0.3 })));
}
// Result of a Wi-Fi test in plain words
function testText(t) {
    if (t.state !== "ok")
        return `${t.ssid ? `Couldn't connect to ${t.ssid}: ` : ""}${t.msg || "no answer"}.`;
    if (t.reach !== "ok")
        return `Connected to ${t.ssid}, but your phone can't reach the Pico there. Is it a guest network?`;
    return t.inet === "ok" ? `Connected to ${t.ssid}. Everything works.` : `Connected to ${t.ssid}. It has no internet, but the phone page works.`;
}
// Starts a test and waits for its result
async function runTest(begin) {
    try {
        const start = await begin;
        if (start.seq === undefined)
            return { good: false, text: start.msg || "The Pico didn't answer. Try again." };
        for (let k = 0; k < 60; k++) {
            await new Promise((r) => setTimeout(r, 1000));
            const t = await wifiResult();
            if (!t || t.state === "checking")
                continue;
            if (t.seq === start.seq)
                return { good: t.state === "ok" && t.reach === "ok", text: testText(t) };
            break;
        }
    }
    catch (e) { /* said below */ }
    return { good: false, text: "No result. Try again." };
}
function Result({ r }) {
    const color = r.good ? GREEN : RED;
    return window.SP_REACT.createElement("div", { style: { margin: "6px 0", padding: "9px 12px", borderRadius: 8, fontSize: 13, lineHeight: 1.35, borderLeft: `3px solid ${color}`,
            background: `color-mix(in srgb, ${color} 14%, transparent)` } }, r.text);
}
// Pick a network, type its password, connect. Saved only if it works.
function WifiModal({ closeModal, current }) {
    const [nets, setNets] = SP_REACT.useState(null); // null = still looking
    const [net, setNet] = SP_REACT.useState(null); // chosen; ssid "" = type the name
    const [name, setName] = SP_REACT.useState("");
    const [password, setPassword] = SP_REACT.useState("");
    const [busy, setBusy] = SP_REACT.useState(""); // name of the network being tried
    const [result, setResult] = SP_REACT.useState(null);
    const alive = SP_REACT.useRef(true);
    const look = async () => {
        setNets(null);
        for (let k = 0; k < 12 && alive.current; k++) {
            let r = null;
            try {
                r = await wifiNetworks(k === 0);
            }
            catch (e) { /* again */ }
            if (r && !r.scanning && (r.list.length > 0 || k > 3)) {
                if (alive.current)
                    setNets(r.list);
                return;
            }
            await new Promise((x) => setTimeout(x, 1000));
        }
        if (alive.current)
            setNets([]);
    };
    SP_REACT.useEffect(() => { look(); return () => { alive.current = false; }; }, []);
    const go = async (label, begin) => {
        setBusy(label);
        setResult(null);
        const r = await runTest(begin());
        if (!alive.current) {
            toaster.toast({ title: "Pico Wi-Fi", body: r.text });
            return;
        } // window closed meanwhile
        setBusy("");
        setResult(r);
    };
    const ssid = net?.ssid || name.trim();
    const pick = (n) => {
        setResult(null);
        setPassword("");
        setNet(n);
        if (n.ssid && !n.lock)
            go(n.ssid, () => wifiJoin(n.ssid, ""));
    };
    const row = { display: "flex", alignItems: "center", gap: 12, width: "100%", textAlign: "left", margin: "0 0 6px", padding: "10px 14px" };
    const grow = { flex: 1, minWidth: 0, overflow: "hidden", textOverflow: "ellipsis", whiteSpace: "nowrap" };
    let body;
    if (busy) {
        body = window.SP_REACT.createElement("div", { style: { textAlign: "center", padding: "30px 0" } },
            window.SP_REACT.createElement(DFL.Spinner, { style: { width: 40 } }),
            window.SP_REACT.createElement("div", { style: { marginTop: 14 } },
                "Connecting to ",
                busy,
                "\u2026"),
            window.SP_REACT.createElement("div", { style: { color: MUTED, fontSize: 13, marginTop: 4 } }, "Up to 30 seconds"));
    }
    else if (result?.good) {
        body = window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
            window.SP_REACT.createElement(Result, { r: result }),
            window.SP_REACT.createElement(DFL.DialogButtonPrimary, { style: { marginTop: 10 }, onClick: () => closeModal?.() }, "Done"));
    }
    else if (net && (net.lock || !net.ssid)) {
        body = window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
            result && window.SP_REACT.createElement(Result, { r: result }),
            !net.ssid && window.SP_REACT.createElement(DFL.TextField, { label: "Network name", value: name, focusOnMount: true, onChange: (e) => setName(e.target.value) }),
            window.SP_REACT.createElement(DFL.TextField, { label: net.ssid ? `Password for ${net.ssid}` : "Password (empty if it has none)", value: password, bIsPassword: true, focusOnMount: !!net.ssid, onChange: (e) => setPassword(e.target.value) }),
            window.SP_REACT.createElement(DFL.Focusable, { style: { display: "flex", gap: 10, marginTop: 14 }, "flow-children": "horizontal" },
                window.SP_REACT.createElement(DFL.DialogButton, { onClick: () => { setNet(null); setResult(null); } }, "Back"),
                window.SP_REACT.createElement(DFL.DialogButtonPrimary, { disabled: !ssid || (net.lock ? password.length < 8 : password.length > 0 && password.length < 8), onClick: () => go(ssid, () => wifiJoin(ssid, password)) }, "Connect")));
    }
    else {
        body = window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
            result && window.SP_REACT.createElement(Result, { r: result }),
            window.SP_REACT.createElement(DFL.DialogButton, { style: row, onClick: () => go("this console's Wi-Fi", () => wifiTest(true)) },
                window.SP_REACT.createElement(FaGamepad, null),
                window.SP_REACT.createElement("span", { style: grow }, "Same Wi-Fi as this console"),
                window.SP_REACT.createElement("span", { style: { fontSize: 12, opacity: .7 } }, "no password needed")),
            window.SP_REACT.createElement("div", { style: { color: MUTED, fontSize: 13, margin: "12px 2px 6px" } }, nets === null ? "Looking for networks…" : nets.length ? "Or choose one" : "No networks found"),
            nets?.map((n) => window.SP_REACT.createElement(DFL.DialogButton, { key: n.ssid, style: row, onClick: () => pick(n) },
                window.SP_REACT.createElement(Bars, { rssi: n.rssi }),
                window.SP_REACT.createElement("span", { style: grow }, n.ssid),
                n.ssid === current && window.SP_REACT.createElement("span", { style: { fontSize: 12, color: GREEN } }, "used now"),
                n.lock && window.SP_REACT.createElement(FaLock, { size: 12 }))),
            nets && window.SP_REACT.createElement(DFL.DialogButton, { style: row, onClick: () => pick({ ssid: "", rssi: 0, lock: false }) },
                window.SP_REACT.createElement(FaWifi, null),
                window.SP_REACT.createElement("span", { style: grow }, "Type a name\u2026")),
            nets && window.SP_REACT.createElement(DFL.DialogButton, { style: row, onClick: look },
                window.SP_REACT.createElement(FaClock, null),
                window.SP_REACT.createElement("span", { style: grow }, "Search again")),
            window.SP_REACT.createElement("div", { style: { color: MUTED, fontSize: 12, marginTop: 8 } }, "The Pico sees only 2.4 GHz networks. Choose one your phone uses too."));
    }
    return window.SP_REACT.createElement(DFL.ModalRoot, { closeModal: closeModal, onCancel: closeModal },
        window.SP_REACT.createElement(DFL.DialogHeader, null, "Wi-Fi for the phone page"),
        window.SP_REACT.createElement(DFL.DialogBody, null, body));
}
// The whole panel while an update runs: how far, what is done, what comes next
const PHASES = ["Download", "Pico", "Pico restarts", "Console"]; // the Pico first: the console part reloads this panel
function UpdateScreen({ u }) {
    const phase = u.phase ?? 0, percent = u.percent ?? 0;
    return (window.SP_REACT.createElement(DFL.PanelSection, null,
        window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.Focusable, { onActivate: () => { }, noFocusRing: true, style: { textAlign: "center", padding: "14px 0 4px" } },
                window.SP_REACT.createElement(DFL.Spinner, { style: { width: 44, height: 44 } }),
                window.SP_REACT.createElement("div", { style: { fontSize: 18, fontWeight: 700, marginTop: 10 } },
                    "Updating\u2026 ",
                    percent,
                    " %"),
                window.SP_REACT.createElement("div", { style: { height: 8, borderRadius: 4, background: "rgba(255,255,255,.15)", margin: "14px 0", overflow: "hidden" } },
                    window.SP_REACT.createElement("div", { style: { width: percent + "%", height: "100%", borderRadius: 4, background: "#1a9fff", transition: "width 2s linear" } })),
                window.SP_REACT.createElement("div", { style: { textAlign: "left", margin: "0 auto", width: "fit-content" } }, PHASES.map((name, i) => ({ name, i })).filter(({ i }) => !(i === 3 && u.console_part === false) && !((i === 1 || i === 2) && u.pico_part === false))
                    .map(({ name, i }, n) => window.SP_REACT.createElement("div", { key: name, style: { display: "flex", alignItems: "center", gap: 10, padding: "5px 0", opacity: i > phase ? 0.45 : 1 } },
                    window.SP_REACT.createElement("span", { style: { width: 20, height: 20, borderRadius: "50%", flex: "none", display: "flex", alignItems: "center", justifyContent: "center", fontSize: 11,
                            background: i < phase ? GREEN : i === phase ? "#1a9fff" : "rgba(255,255,255,.2)" } }, i < phase ? window.SP_REACT.createElement(FaCheck, null) : n + 1),
                    window.SP_REACT.createElement("span", { style: { fontWeight: i === phase ? 700 : 400 } }, name)))),
                phase >= 2 && window.SP_REACT.createElement("div", { style: { fontSize: 13, lineHeight: 1.4, marginTop: 12, color: phase === 3 ? YELLOW : MUTED } }, u.text),
                window.SP_REACT.createElement("div", { style: { fontSize: 13, color: MUTED, marginTop: 8 } }, "Don't turn the console off.")))));
}
// space between the blocks of the panel
const Gap = () => window.SP_REACT.createElement("div", { style: { height: 14 } });
// Everything about updates in one place: what is installed, is there something newer, Update / Check, Stable or Testing
function UpdateSection({ u }) {
    const [started, setStarted] = SP_REACT.useState(false);
    const [failed, setFailed] = SP_REACT.useState("");
    const [checking, setChecking] = SP_REACT.useState(false);
    const [said, setSaid] = SP_REACT.useState(null);
    const busy = u.step === "busy" || started;
    SP_REACT.useEffect(() => { if (u.step)
        setStarted(false); }, [u.step]);
    SP_REACT.useEffect(() => { setSaid(null); }, [u.latest, u.channel]);
    const start = async () => {
        setStarted(true);
        setFailed("");
        let r = "The update didn't start. Try again.";
        try {
            r = await updateStart();
        }
        catch (e) { /* said */ }
        if (r) {
            setStarted(false);
            setFailed(r);
        }
    };
    const check = async () => {
        setChecking(true);
        setSaid(null);
        let r = { ok: false, text: "The check didn't work. Try again." };
        try {
            r = await updateLook();
        }
        catch (e) { /* said */ }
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
    return (window.SP_REACT.createElement(DFL.PanelSection, { title: "Update" },
        window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.Field, { focusable: true, icon: window.SP_REACT.createElement(Badge, { color: error ? RED : u.available ? "#1a9fff" : ready || !u.step ? GREEN : "#1a9fff" }, u.available || busy ? window.SP_REACT.createElement(FaDownload, null) : window.SP_REACT.createElement(FaCheck, null)), label: label, description: text })),
        !busy && window.SP_REACT.createElement(DFL.PanelSectionRow, null, u.available
            ? window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", bottomSeparator: "none", onClick: start }, failed || u.step === "error" ? "Try again" : "Update")
            : window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", bottomSeparator: "none", disabled: checking, onClick: check }, checking ? "Checking…" : "Check for updates")),
        !busy && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.DropdownItem, { label: "Get", layout: "below", rgOptions: CHANNELS, selectedOption: u.channel ?? "release", description: u.channel === "dev" ? "Every change on the dev branch. For testing, may have bugs." : undefined, onChange: async (o) => {
                    let ok = false;
                    try {
                        ok = await setChannel(o.data);
                    }
                    catch (e) { /* said below */ }
                    toaster.toast({ title: "BC-250", body: !ok ? "Not saved. Try again." : o.data === "dev"
                            ? "Testing: Update now follows the dev branch." : "Stable: releases only, from the next release on." });
                } }))));
}
function PhoneSection({ st, cfg, change }) {
    const [testing, setTesting] = SP_REACT.useState(false);
    const [result, setResult] = SP_REACT.useState(null);
    const alive = SP_REACT.useRef(true);
    SP_REACT.useEffect(() => () => { alive.current = false; }, []);
    const test = async (copy) => {
        setTesting(true);
        setResult(null);
        const r = await runTest(wifiTest(copy));
        if (alive.current) {
            setTesting(false);
            setResult(r);
        }
        else
            toaster.toast({ title: "Pico Wi-Fi", body: r.text }); // the menu was closed
    };
    const w = st.wifi;
    const on = cfg.wifi_mode !== 3;
    const broken = !w.ssid || (w.last !== "" && w.last !== "ok"); // "" = not tried yet
    return (window.SP_REACT.createElement(DFL.PanelSection, { title: "Phone page" },
        window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.Field, { focusable: true, icon: window.SP_REACT.createElement(Badge, { color: !on ? "#9aa0a6" : broken ? RED : GREEN },
                    window.SP_REACT.createElement(FaMobileAlt, null)), label: !on ? "Only while the console is on" : !w.ssid ? "Wi-Fi isn't set up" : broken ? "Wi-Fi doesn't work" : "Ready", description: window.SP_REACT.createElement("div", { style: { display: "flex", alignItems: "center", gap: 8 } },
                    on && !broken && !!w.rssi && window.SP_REACT.createElement(Bars, { rssi: w.rssi }),
                    window.SP_REACT.createElement("span", null, !on ? "Open bc250.local on your phone" : !w.ssid ? "Press the button below" : broken ? `${w.ssid}: ${w.last}` : `${w.ssid} · open bc250.local`)) })),
        on && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", bottomSeparator: "none", disabled: testing, onClick: () => test(broken) }, testing ? "One moment, up to 30 s…" : broken ? "Use this console's Wi-Fi" : "Test connection")),
        on && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", disabled: testing, onClick: () => DFL.showModal(window.SP_REACT.createElement(WifiModal, { current: w.ssid ?? "" })) }, "Choose another Wi-Fi")),
        result && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(Result, { r: result })),
        window.SP_REACT.createElement(DFL.PanelSectionRow, null,
            window.SP_REACT.createElement(DFL.ToggleField, { label: "Works when console is off", checked: on, onChange: (v) => change("wifi_mode", v ? 1 : 3) }))));
}
function Content() {
    const [s, setS] = SP_REACT.useState(null);
    const [cfg, setCfg] = SP_REACT.useState(null);
    const [problem, setProblem] = SP_REACT.useState("");
    const [updating, setUpdating] = SP_REACT.useState(null);
    const updateSeen = SP_REACT.useRef(0); // when it last was under way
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
                    // during an update the Pico and its service are gone for a while: that's no problem to report
                    if (r.update?.step === "busy") {
                        updateSeen.current = Date.now();
                        setUpdating(r.update);
                    }
                    else if (r.update || Date.now() - updateSeen.current > 40000) {
                        updateSeen.current = 0;
                        setUpdating(null);
                    }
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
                        setProblem(r.error || "The Pico didn't answer. One moment.");
                    }
                }
                catch (e) {
                    if (alive && ++misses.current >= 2)
                        setProblem("The plugin stopped. Restart the console.");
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
        setCfg({ ...old, [key]: value });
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
    if (updating)
        return window.SP_REACT.createElement(UpdateScreen, { u: updating });
    if (problem) {
        return window.SP_REACT.createElement(DFL.PanelSection, null,
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { focusable: true, icon: window.SP_REACT.createElement(Badge, { color: RED },
                        window.SP_REACT.createElement(FaPowerOff, null)), label: "Not connected", description: problem })));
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
    return (window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
        window.SP_REACT.createElement(DFL.PanelSection, null,
            t && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement("div", { style: { display: "flex", gap: 6, padding: "4px 0 6px" } },
                    window.SP_REACT.createElement(Tile, { icon: window.SP_REACT.createElement(FaThermometerHalf, null), value: t.gpu, unit: "\u00B0C", hot: 85 }),
                    window.SP_REACT.createElement(Tile, { icon: window.SP_REACT.createElement(FaMicrochip, null), value: t.cpu, unit: "\u00B0C", hot: 90 }),
                    window.SP_REACT.createElement(Tile, { icon: window.SP_REACT.createElement(FaBolt, null), value: t.watt, unit: "W" }))),
            (s.vram || s.ram_free != null) && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement("div", { style: { display: "flex", gap: 6, padding: "0 0 6px" } },
                    s.vram && window.SP_REACT.createElement(Tile, { icon: window.SP_REACT.createElement(FaMemory, null), label: "VRAM", value: s.vram.used.toFixed(1), unit: `/ ${s.vram.total.toFixed(1)} GB` }),
                    s.ram_free != null && window.SP_REACT.createElement(Tile, { icon: window.SP_REACT.createElement(FaMemory, null), label: "Free RAM", value: s.ram_free, unit: "GB", low: 0.7 }))),
            !!s.fans?.length && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement("div", { style: { display: "flex", gap: 6, padding: "0 0 8px" } }, s.fans.map((f) => window.SP_REACT.createElement("div", { key: f.name, style: { flex: 1, minWidth: 0, display: "flex" } },
                    window.SP_REACT.createElement(Tile, { icon: window.SP_REACT.createElement(FaFan, null), label: f.name, value: f.rpm, unit: "rpm" }))))),
            cfg.auto_off > 0 && left >= 0 && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { focusable: true, icon: window.SP_REACT.createElement(Badge, { color: left <= 300 ? RED : YELLOW },
                        window.SP_REACT.createElement(FaPowerOff, null)), label: left <= 60 ? `Turns off in ${left} s` : `Turns off in ${Math.ceil(left / 60)} min`, description: "Press any button to stay on" }))),
        window.SP_REACT.createElement(Gap, null),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Controllers" },
            st.ctrls.length === 0 && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.Field, { icon: window.SP_REACT.createElement(Badge, { color: "#9aa0a6" },
                        window.SP_REACT.createElement(FaGamepad, null)), label: "None yet", description: "Pair one with the button below" })),
            sorted(st.ctrls).map((c) => (window.SP_REACT.createElement(DFL.PanelSectionRow, { key: c.addr },
                window.SP_REACT.createElement(DFL.Field, { focusable: true, icon: window.SP_REACT.createElement(Badge, { color: c.conn ? GREEN : "#9aa0a6" },
                        window.SP_REACT.createElement(FaGamepad, null)), label: c.name, description: !c.conn ? "Not connected" : c.sig && c.sig < -80 ? "Connected · weak signal, move closer" : "Connected" },
                    window.SP_REACT.createElement(Battery, { c: c }))))),
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.ButtonItem, { layout: "below", disabled: st.pair.active, description: st.pair.active ? "Hold the pairing button on the new controller now." : undefined, onClick: () => run("pair", "Pairing didn't start. Try again.") }, st.pair.active ? `Waiting… ${st.pair.left} s` : "Add a controller"))),
        window.SP_REACT.createElement(Gap, null),
        window.SP_REACT.createElement(PhoneSection, { st: st, cfg: cfg, change: change }),
        window.SP_REACT.createElement(Gap, null),
        window.SP_REACT.createElement(DFL.PanelSection, { title: "Settings" },
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.DropdownItem, { icon: window.SP_REACT.createElement(FaClock, null), label: "Turn off when not used", layout: "below", rgOptions: auto, selectedOption: cfg.auto_off, onChange: (o) => change("auto_off", o.data) })),
            cfg.buzzer.usable && window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement(DFL.DropdownItem, { icon: window.SP_REACT.createElement(FaVolumeUp, null), label: "Beeps", layout: "below", rgOptions: options(SOUND), selectedOption: cfg.sound, onChange: async (o) => { await change("sound", o.data); if (o.data !== 2)
                        action("beep"); } }))),
        s.update && window.SP_REACT.createElement(window.SP_REACT.Fragment, null,
            window.SP_REACT.createElement(Gap, null),
            window.SP_REACT.createElement(UpdateSection, { u: s.update })),
        window.SP_REACT.createElement(DFL.PanelSection, null,
            window.SP_REACT.createElement(DFL.PanelSectionRow, null,
                window.SP_REACT.createElement("div", { style: { textAlign: "center", fontSize: 12, color: MUTED, padding: "8px 0" } },
                    s.disk_free != null && window.SP_REACT.createElement("div", null,
                        s.disk_free,
                        " GB free on the disk"),
                    s.update?.console ? `Console ${s.update.console} · ` : "",
                    "Pico ",
                    st.version)))));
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
// Sent by main.py: the panel may be closed, and the controllers are about to stop
function updateStep(step, text) {
    toaster.toast({
        title: step === "restart" ? "Controllers stop for 20 seconds" : step === "done" ? "Update finished" : "The update didn't work",
        body: step === "restart" ? "The Pico restarts. Then press the controller's middle button." : text,
        icon: window.SP_REACT.createElement(FaDownload, null),
        duration: 10000,
        critical: step === "restart",
    });
}
// Sent by main.py: the Pico stopped answering (it restarts by itself), then it is back
function picoLost() {
    toaster.toast({ title: "Controllers stopped", body: "The Pico is restarting. Back in about 20 seconds.", icon: window.SP_REACT.createElement(DFL.Spinner, { style: { width: 24, height: 24 } }),
        duration: 20000, critical: true });
}
function picoBack() {
    toaster.toast({ title: "The Pico is back", body: "Press your controller's middle button.", icon: window.SP_REACT.createElement(FaGamepad, null), duration: 15000, critical: true });
}
// Sent by main.py once after the console has started
function wifiProblem(problem) {
    toaster.toast({
        title: problem === "none" ? "The Pico has no Wi-Fi" : "The Pico can't join your Wi-Fi",
        body: "To fix it: ... button, plug icon, BC-250, \"Use this console's Wi-Fi\".",
        icon: window.SP_REACT.createElement(FaWifi, null),
        duration: 10000,
    });
}
var index = definePlugin(() => {
    addEventListener("wifi_problem", wifiProblem);
    addEventListener("auto_off_warning", autoOffWarning);
    addEventListener("update_step", updateStep);
    addEventListener("pico_lost", picoLost);
    addEventListener("pico_back", picoBack);
    return {
        name: "BC-250",
        content: window.SP_REACT.createElement(Content, null),
        icon: window.SP_REACT.createElement(FaPowerOff, null),
        onDismount() {
            removeEventListener("update_step", updateStep);
            removeEventListener("pico_lost", picoLost);
            removeEventListener("pico_back", picoBack);
            removeEventListener("auto_off_warning", autoOffWarning);
            removeEventListener("wifi_problem", wifiProblem);
        },
    };
});

export { index as default };
//# sourceMappingURL=index.js.map
