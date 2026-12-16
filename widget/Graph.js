.pragma library

// Four equally spaced, whole-number ticks around what was read. From CPU Temp
// Compact (MIT, Copyright (c) 2026 RobbieUK1); load and watts never go below 0.
function range(values) {
  if (!values.length) values = [0, 100]
  var min = Math.min.apply(null, values)
  var max = Math.max.apply(null, values)
  var margin = Math.max(2, (max - min) * 0.15)
  var desired = (max - min + margin * 2) / 3
  var magnitude = Math.pow(10, Math.floor(Math.log(desired) / Math.LN10))
  var step = Math.max(1, Math.ceil(desired / magnitude) * magnitude)
  var low = Math.max(0, Math.floor((min - margin) / step) * step)
  while (low + step * 3 < max + margin) step += magnitude
  return { low: low, high: low + step * 3, step: step }
}
