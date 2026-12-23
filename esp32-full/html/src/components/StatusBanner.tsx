import React from 'react';
import { SystemState } from '../types';

const SENSOR_NAMES = ['Tank', 'FL', 'FR', 'RL', 'RR'];
const BAG_NAMES = ['FL', 'FR', 'RL', 'RR'];

// Always visible above the gauges when readings or outputs can't be trusted
export const StatusBanner: React.FC<{ state: SystemState }> = ({ state }) => {
  const alerts: string[] = [];
  if (!state.connected) {
    alerts.push('Not connected. Readings are not live.');
  } else {
    const sensors = SENSOR_NAMES.filter((_, i) => state.sensorFaults?.[i]);
    if (sensors.length) alerts.push(`Sensor fault: ${sensors.join(', ')}`);
    if (state.pumpFault) alerts.push('Pumps hit run limit. Turn pumps off and on to retry.');
    const valves = BAG_NAMES.filter((_, i) => state.timeouts?.[i]);
    if (valves.length) alerts.push(`Valve timed out: ${valves.join(', ')}`);
  }
  const demo = state.connected && state.demo;
  if (!alerts.length && !demo) return null;

  return (
    <div role="alert" className="shrink-0 z-20 text-center text-xs sm:text-sm font-bold text-white">
      {alerts.map(a => <div key={a} className="bg-red-700 px-3 py-1.5">{a}</div>)}
      {demo && <div className="bg-amber-700 px-3 py-1.5">Demo mode. Pressures are simulated, outputs are off.</div>}
    </div>
  );
};
