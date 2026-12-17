.pragma library

// What the bar can show, in the order the menu lists it.
var all = ["cpu", "temperature", "gpu", "memory", "power", "netDown", "netUp", "diskRead", "diskWrite"]

// The setting is figures separated by commas; a single one, as older versions
// saved, reads the same way. Anything unknown is dropped.
function chosen(setting) {
  var found = []
  String(setting === undefined || setting === null ? "" : setting).split(/[\s,]+/).forEach(function(name) {
    if (all.indexOf(name) >= 0 && found.indexOf(name) < 0) found.push(name)
  })
  return found.length ? found : ["cpu"]
}

// New figures go to the end, so the order of choosing is the order shown. The
// last one stays: an empty widget could not be clicked to bring it back.
function toggled(figures, name) {
  if (figures.indexOf(name) < 0) return figures.concat([name])
  return figures.length > 1 ? figures.filter(function(other) { return other !== name }) : figures
}

// The figures as the bar groups them. Download and upload become one group,
// where the first of them was, if they are to be kept together.
function groups(figures, together) {
  var pair = ["netDown", "netUp"]
  if (!together || !pair.every(function(name) { return figures.indexOf(name) >= 0 }))
    return figures.map(function(name) { return [name] })
  var both = figures.filter(function(name) { return pair.indexOf(name) >= 0 })
  return figures.filter(function(name) { return name !== both[1] })
    .map(function(name) { return name === both[0] ? both : [name] })
}

function isRate(name) { return ["netDown", "netUp", "diskRead", "diskWrite"].indexOf(name) >= 0 }

// The unit a rate reads best in, changing at 1000 so it never needs four digits.
function rateUnit(bytes) {
  var units = ["K", "M", "G"]
  var value = bytes / 1024, i = 0
  while (value >= 999.5 && i < units.length - 1) { value /= 1024; i++ }
  return { letter: units[i], size: Math.pow(1024, i + 1), decimals: i > 0 && value < 9.95 ? 1 : 0 }
}

// Received and sent bytes of each named adapter, from /proc/net/dev.
function adapters(text, names) {
  var found = {}
  text.split("\n").forEach(function(line) {
    var at = line.lastIndexOf(":")
    var name = line.slice(0, at).trim()
    if (at < 0 || names.indexOf(name) < 0) return
    var parts = line.slice(at + 1).trim().split(/\s+/).map(Number)
    found[name] = [parts[0], parts[8]]
  })
  return found
}

// How far two counters moved over every source seen both times. One that went
// backwards (an adapter that came back) counts as still.
function moved(before, after) {
  var sum = [0, 0]
  for (var name in after) {
    if (!before[name]) continue
    sum[0] += Math.max(0, after[name][0] - before[name][0])
    sum[1] += Math.max(0, after[name][1] - before[name][1])
  }
  return sum
}

// Bytes read and written, from a disk's stat file. The kernel counts in
// 512-byte sectors whatever the disk's own are.
function sectors(text) {
  var parts = text.trim().split(/\s+/).map(Number)
  return parts.length < 7 ? null : [parts[2] * 512, parts[6] * 512]
}
