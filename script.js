
import { initializeApp } from "https://www.gstatic.com/firebasejs/10.12.2/firebase-app.js";

import {
  getDatabase,
  ref,
  onValue,
  set
} from "https://www.gstatic.com/firebasejs/10.12.2/firebase-database.js";

import {
  getAuth,
  signInAnonymously
} from "https://www.gstatic.com/firebasejs/10.12.2/firebase-auth.js";

// =====================================================
// GIAN FIREBASE CONFIGURATION
// =====================================================

const firebaseConfig = {
  apiKey: "AIzaSyA2asUvUStpwcfK0Sk710jhHSHvUcS1Cs4",
  authDomain: "gian-8f559.firebaseapp.com",
  databaseURL: "https://gian-8f559-default-rtdb.europe-west1.firebasedatabase.app",
  projectId: "gian-8f559",
  storageBucket: "gian-8f559.firebasestorage.app",
  messagingSenderId: "116902822790",
  appId: "1:116902822790:web:0f959cac7580d8bdc6a207",
  measurementId: "G-MHXTS1H3DH"
};

// =====================================================
// FIREBASE INITIALIZATION
// =====================================================

const firebaseApp = initializeApp(firebaseConfig);
const database = getDatabase(firebaseApp);
const auth = getAuth(firebaseApp);

const dataRef = ref(database, "ESP32_Data");
const relayRef = ref(database, "Relay_Control");

// =====================================================
// GLOBAL VARIABLES
// =====================================================

let allSensorData = {};
let selectedDate = "";
let sensorChart = null;

let relayStates = {
  LED1: false,
  LED2: false
};

let relayAuthReady = false;
let relayDataReady = false;

// =====================================================
// DOM ELEMENTS
// =====================================================

const currentTemperature = document.getElementById("currentTemperature");
const currentHumidity = document.getElementById("currentHumidity");
const historyDate = document.getElementById("historyDate");
const historyBody = document.getElementById("historyTableBody");
const recordCount = document.getElementById("recordCount");
const totalRecordCount = document.getElementById("totalRecordCount");
const toggleHistory = document.getElementById("toggleHistory");
const historyContent = document.getElementById("historyContent");
const statusText = document.getElementById("statusText");
const statusDot = document.getElementById("statusDot");

// =====================================================
// FIREBASE STATUS
// =====================================================

function setFirebaseStatus(text, connected) {
  statusText.textContent = text;

  if (connected) {
    statusDot.classList.add("connected");
  } else {
    statusDot.classList.remove("connected");
  }
}

// =====================================================
// NUMBER HELPERS
// =====================================================

function toNumber(value) {
  const number = Number(value);
  return Number.isFinite(number) ? number : null;
}

function formatNumber(value) {
  if (value === null || value === undefined) {
    return "--";
  }

  return Number(value).toFixed(1);
}

// =====================================================
// GET AVAILABLE DATES
// =====================================================

function getDateList(data) {
  return Object.keys(data || {})
    .filter(key =>
      data[key] &&
      typeof data[key] === "object" &&
      !Array.isArray(data[key])
    )
    .sort()
    .reverse();
}

// =====================================================
// GET READINGS FOR SELECTED DATE
// =====================================================

function getReadingsForDate(date) {
  const result = [];

  if (!date) return result;

  const dayData = allSensorData[date];

  if (!dayData || typeof dayData !== "object") {
    return result;
  }

  Object.keys(dayData).sort().forEach(time => {
    const reading = dayData[time];

    if (!reading || typeof reading !== "object") {
      return;
    }

    const temperature = toNumber(reading.temperature);
    const humidity = toNumber(reading.humidity);

    if (temperature === null && humidity === null) {
      return;
    }

    result.push({
      time,
      temperature,
      humidity
    });
  });

  return result;
}

// =====================================================
// GET LATEST SENSOR READING
// =====================================================

function getLatestReading(data) {
  let latest = null;

  const dates = Object.keys(data || {}).sort();

  for (const date of dates) {
    const dayData = data[date];

    if (!dayData || typeof dayData !== "object") {
      continue;
    }

    const times = Object.keys(dayData).sort();

    for (const time of times) {
      const reading = dayData[time];

      if (!reading || typeof reading !== "object") {
        continue;
      }

      const temperature = toNumber(reading.temperature);
      const humidity = toNumber(reading.humidity);

      if (temperature === null && humidity === null) {
        continue;
      }

      latest = {
        date,
        time,
        temperature,
        humidity
      };
    }
  }

  return latest;
}

// =====================================================
// COUNT ALL FIREBASE RECORDS
// =====================================================

function countAllRecords(data) {
  let total = 0;

  Object.keys(data || {}).forEach(date => {
    const dayData = data[date];

    if (!dayData || typeof dayData !== "object") {
      return;
    }

    Object.keys(dayData).forEach(time => {
      const reading = dayData[time];

      if (!reading || typeof reading !== "object") {
        return;
      }

      const temperature = toNumber(reading.temperature);
      const humidity = toNumber(reading.humidity);

      if (temperature !== null || humidity !== null) {
        total++;
      }
    });
  });

  return total;
}

// =====================================================
// POPULATE DATE SELECTOR
// =====================================================

function populateDateSelect() {
  const dates = getDateList(allSensorData);

  historyDate.innerHTML = "";

  if (dates.length === 0) {
    const option = document.createElement("option");
    option.value = "";
    option.textContent = "NO DATES AVAILABLE";
    historyDate.appendChild(option);
    return;
  }

  dates.forEach(date => {
    const option = document.createElement("option");
    option.value = date;
    option.textContent = date;
    historyDate.appendChild(option);
  });

  if (!dates.includes(selectedDate)) {
    selectedDate = dates[0];
  }

  historyDate.value = selectedDate;
}

// =====================================================
// UPDATE CURRENT SENSOR VALUES
// =====================================================

function updateCurrentReading() {
  const latest = getLatestReading(allSensorData);

  if (!latest) {
    currentTemperature.textContent = "-- °C";
    currentHumidity.textContent = "-- %";
    return;
  }

  currentTemperature.textContent =
    formatNumber(latest.temperature) + " °C";

  currentHumidity.textContent =
    formatNumber(latest.humidity) + " %";
}

// =====================================================
// UPDATE SENSOR GRAPH
// =====================================================

function updateChart() {
  if (typeof Chart === "undefined") {
    console.error("Chart.js is not loaded.");
    return;
  }

  const date = historyDate.value;
  const readings = getReadingsForDate(date);

  const labels = readings.map(item => item.time);
  const temperatures = readings.map(item => item.temperature);
  const humidities = readings.map(item => item.humidity);

  const canvas = document.getElementById("sensorChart");

  if (!canvas) return;

  if (sensorChart) {
    sensorChart.destroy();
    sensorChart = null;
  }

  sensorChart = new Chart(canvas, {
    type: "line",

    data: {
      labels,

      datasets: [
        {
          label: "Temperature (°C)",
          data: temperatures,
          yAxisID: "temperature",
          tension: 0.3,
          borderWidth: 2,
          pointRadius: 3,
          borderColor: "#4c9fff",
          backgroundColor: "rgba(76,159,255,0.10)",
          spanGaps: true
        },
        {
          label: "Humidity (%)",
          data: humidities,
          yAxisID: "humidity",
          tension: 0.3,
          borderWidth: 2,
          pointRadius: 3,
          borderColor: "#8abfff",
          backgroundColor: "rgba(138,191,255,0.08)",
          spanGaps: true
        }
      ]
    },

    options: {
      responsive: true,
      maintainAspectRatio: false,

      interaction: {
        mode: "index",
        intersect: false
      },

      plugins: {
        legend: {
          labels: {
            color: "#b7c1c9"
          }
        }
      },

      scales: {
        x: {
          ticks: {
            color: "#697681"
          },
          grid: {
            color: "#252d34"
          }
        },

        temperature: {
          type: "linear",
          position: "left",

          title: {
            display: true,
            text: "Temperature (°C)",
            color: "#697681"
          },

          ticks: {
            color: "#697681"
          },

          grid: {
            color: "#252d34"
          }
        },

        humidity: {
          type: "linear",
          position: "right",

          title: {
            display: true,
            text: "Humidity (%)",
            color: "#697681"
          },

          ticks: {
            color: "#697681"
          },

          grid: {
            drawOnChartArea: false
          }
        }
      }
    }
  });
}

// =====================================================
// UPDATE SENSOR HISTORY TABLE
// =====================================================

function updateHistory() {
  const date = historyDate.value;
  const readings = getReadingsForDate(date);

  historyBody.innerHTML = "";
  recordCount.textContent = readings.length;

  if (readings.length === 0) {
    const row = document.createElement("tr");
    row.classList.add("empty-row");

    const cell = document.createElement("td");
    cell.colSpan = 3;
    cell.textContent = "NO SENSOR DATA";

    row.appendChild(cell);
    historyBody.appendChild(row);
    return;
  }

  readings.slice().reverse().forEach((reading, index) => {
    const row = document.createElement("tr");

    if (index === 0) {
      row.classList.add("latest");
    }

    const timeCell = document.createElement("td");
    const temperatureCell = document.createElement("td");
    const humidityCell = document.createElement("td");

    timeCell.textContent = reading.time;

    temperatureCell.textContent =
      formatNumber(reading.temperature) + " °C";

    humidityCell.textContent =
      formatNumber(reading.humidity) + " %";

    row.appendChild(timeCell);
    row.appendChild(temperatureCell);
    row.appendChild(humidityCell);

    historyBody.appendChild(row);
  });
}

// =====================================================
// UPDATE COMPLETE DASHBOARD
// =====================================================

function updateDashboard() {
  const dates = getDateList(allSensorData);

  updateCurrentReading();

  totalRecordCount.textContent =
    countAllRecords(allSensorData);

  if (dates.length === 0) {
    selectedDate = "";
    populateDateSelect();
    updateChart();
    updateHistory();
    return;
  }

  if (!dates.includes(selectedDate)) {
    selectedDate = dates[0];
  }

  populateDateSelect();
  updateChart();
  updateHistory();
}

// =====================================================
// RELAY DISPLAY
// =====================================================

function updateRelayDisplay(relayNumber, isOn) {
  const status = document.getElementById(
    `relay${relayNumber}Status`
  );

  const button = document.getElementById(
    `relay${relayNumber}Button`
  );

  if (!status || !button) return;

  status.textContent = isOn ? "ON" : "OFF";
  button.textContent = isOn ? "TURN OFF" : "TURN ON";

  if (isOn) {
    status.classList.add("on");
  } else {
    status.classList.remove("on");
  }

  button.disabled = !(relayAuthReady && relayDataReady);
}

// =====================================================
// UPDATE BOTH RELAYS FROM FIREBASE
// =====================================================

function updateAllRelayDisplays() {
  updateRelayDisplay(1, relayStates.LED1);
  updateRelayDisplay(2, relayStates.LED2);
}

// =====================================================
// CONTROL RELAY THROUGH FIREBASE
// =====================================================

async function controlRelay(relayNumber, turnOn) {
  const button = document.getElementById(
    `relay${relayNumber}Button`
  );

  if (!relayAuthReady) {
    alert("Relay authorization is not ready. Please wait.");
    return;
  }

  if (!relayDataReady) {
    alert("Waiting for Firebase relay data.");
    return;
  }

  const relayKey = relayNumber === 1 ? "LED1" : "LED2";

  button.disabled = true;

  try {
    await set(
      ref(database, `Relay_Control/${relayKey}`),
      Boolean(turnOn)
    );

    console.log(
      `[FIREBASE RELAY] ${relayKey}: ${turnOn ? "ON" : "OFF"}`
    );

  } catch (error) {
    console.error("RELAY CONTROL ERROR:", error);

    alert(
      "Unable to control relay. Check Firebase Authentication and Database Rules."
    );

  } finally {
    button.disabled = !(relayAuthReady && relayDataReady);
  }
}

// =====================================================
// RELAY BUTTON EVENTS
// =====================================================

document.getElementById("relay1Button")
  .addEventListener("click", () => {
    controlRelay(1, !relayStates.LED1);
  });

document.getElementById("relay2Button")
  .addEventListener("click", () => {
    controlRelay(2, !relayStates.LED2);
  });

// Disable relay buttons until Firebase is ready.
document.getElementById("relay1Button").disabled = true;
document.getElementById("relay2Button").disabled = true;

// =====================================================
// DATE SELECTOR EVENT
// =====================================================

historyDate.addEventListener("change", function() {
  selectedDate = this.value;
  updateChart();
  updateHistory();
});

// =====================================================
// SHOW / HIDE HISTORY
// =====================================================

toggleHistory.addEventListener("click", function() {
  const isHidden = historyContent.classList.contains("hidden");

  if (isHidden) {
    historyContent.classList.remove("hidden");
    toggleHistory.textContent = "HIDE HISTORY";
    updateHistory();
  } else {
    historyContent.classList.add("hidden");
    toggleHistory.textContent = "SHOW HISTORY";
  }
});

// =====================================================
// FIREBASE SENSOR LISTENER
// =====================================================

console.log("=================================");
console.log("GIAN // ACTIVITY 6 MONITOR");
console.log("CONNECTING TO FIREBASE");
console.log("Database path: /ESP32_Data");
console.log("=================================");

setFirebaseStatus("CONNECTING", false);

onValue(
  dataRef,

  snapshot => {
    allSensorData = snapshot.val() || {};

    setFirebaseStatus("CONNECTED", true);

    updateDashboard();

    console.log(
      "FIREBASE DATA UPDATED:",
      countAllRecords(allSensorData),
      "records"
    );
  },

  error => {
    console.error("FIREBASE SENSOR READ ERROR:", error);
    setFirebaseStatus("ERROR", false);
  }
);

// =====================================================
// FIREBASE ANONYMOUS AUTHENTICATION
// Allows website visitors to send relay commands.
// =====================================================

signInAnonymously(auth)
  .then(() => {
    relayAuthReady = true;

    console.log("[AUTH] Anonymous authentication successful.");

    updateAllRelayDisplays();
  })
  .catch(error => {
    relayAuthReady = false;

    console.error("[AUTH] Anonymous sign-in failed:", error);

    alert(
      "Relay login failed. Enable Anonymous Authentication in Firebase."
    );

    updateAllRelayDisplays();
  });

// =====================================================
// FIREBASE RELAY LISTENER
// =====================================================

onValue(
  relayRef,

  snapshot => {
    const data = snapshot.val() || {};

    relayStates.LED1 = data.LED1 === true;
    relayStates.LED2 = data.LED2 === true;

    relayDataReady = true;

    updateAllRelayDisplays();

    console.log("[RELAY STATUS]", relayStates);
  },

  error => {
    relayDataReady = false;

    console.error("[RELAY FIREBASE READ ERROR]", error);

    updateAllRelayDisplays();
  }
);

console.log("GIAN ACTIVITY 6 MONITOR READY");
