
import { initializeApp } from "https://www.gstatic.com/firebasejs/12.7.0/firebase-app.js";

import {
  getDatabase,
  ref,
  onValue,
  set
} from "https://www.gstatic.com/firebasejs/12.7.0/firebase-database.js";

import {
  getAuth,
  signInAnonymously,
  onAuthStateChanged
} from "https://www.gstatic.com/firebasejs/12.7.0/firebase-auth.js";

// =====================================================
// KATHERINE FIREBASE CONFIGURATION
// =====================================================

const firebaseConfig = {
  apiKey: "AIzaSyD4fQBHqGxOXbtpXe-BxHpEON9iOalgi3Y",
  authDomain: "kath-aca01.firebaseapp.com",
  databaseURL: "https://kath-aca01-default-rtdb.firebaseio.com",
  projectId: "kath-aca01",
  storageBucket: "kath-aca01.firebasestorage.app",
  messagingSenderId: "146367280763",
  appId: "1:146367280763:web:e6429e4874f629aeb714de",
  measurementId: "G-VZDHV4SN16"
};

// =====================================================
// INITIALIZE FIREBASE
// =====================================================

const firebaseApp = initializeApp(firebaseConfig);
const database = getDatabase(firebaseApp);
const auth = getAuth(firebaseApp);

// =====================================================
// GLOBAL VARIABLES
// =====================================================

let allSensorData = {};
let selectedDate = "";
let sensorChart = null;

let relay1State = false;
let relay2State = false;

let firebaseAuthenticated = false;
let listenersStarted = false;

let relay1Pending = false;
let relay2Pending = false;

// =====================================================
// DOM ELEMENTS
// =====================================================

const statusElement = document.getElementById("firebaseStatus");

const currentTemperature =
  document.getElementById("currentTemperature");

const currentHumidity =
  document.getElementById("currentHumidity");

const historyDate =
  document.getElementById("historyDate");

const historyBody =
  document.getElementById("historyTableBody");

const recordCount =
  document.getElementById("recordCount");

const toggleHistory =
  document.getElementById("toggleHistory");

const historyContent =
  document.getElementById("historyContent");

const led1Status =
  document.getElementById("led1Status");

const led2Status =
  document.getElementById("led2Status");

const led1Button =
  document.getElementById("led1Button");

const led2Button =
  document.getElementById("led2Button");

const relayMessage =
  document.getElementById("relayMessage");

// =====================================================
// FIREBASE STATUS
// =====================================================

function setStatus(message, connected) {
  if (!statusElement) return;

  statusElement.textContent =
    "Firebase Status: " + message;

  statusElement.classList.toggle(
    "status-connected",
    connected
  );

  statusElement.classList.toggle(
    "status-error",
    !connected
  );
}

// =====================================================
// RELAY MESSAGE
// =====================================================

function showRelayMessage(message, isError = false) {
  if (!relayMessage) return;

  relayMessage.textContent = message;

  relayMessage.style.color =
    isError ? "#dc2626" : "#7c3aed";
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
// GET LATEST READING
// =====================================================

function getLatestReading(data) {
  let latest = null;

  const dates = Object.keys(data || {}).sort();

  for (const date of dates) {
    const times = Object.keys(data[date] || {}).sort();

    for (const time of times) {
      const reading = data[date][time];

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
// GET DATE LIST - DESCENDING
// =====================================================

function getDateList(data) {
  return Object.keys(data || {})
    .filter(key =>
      data[key] &&
      typeof data[key] === "object"
    )
    .sort()
    .reverse();
}

// =====================================================
// POPULATE DATE SELECT
// =====================================================

function populateDateSelect() {
  if (!historyDate) return;

  const dates = getDateList(allSensorData);

  historyDate.innerHTML = "";

  if (dates.length === 0) {
    const option = document.createElement("option");

    option.value = "";
    option.textContent = "No dates available";

    historyDate.appendChild(option);

    selectedDate = "";

    return;
  }

  dates.forEach(date => {
    const option = document.createElement("option");

    option.value = date;
    option.textContent = date;

    historyDate.appendChild(option);
  });

  historyDate.value =
    selectedDate && dates.includes(selectedDate)
      ? selectedDate
      : dates[0];

  selectedDate = historyDate.value;
}

// =====================================================
// UPDATE CURRENT SENSOR READING
// =====================================================

function updateCurrentReading() {
  const latest = getLatestReading(allSensorData);

  if (!currentTemperature || !currentHumidity) {
    return;
  }

  if (!latest) {
    currentTemperature.textContent = "-- °C";
    currentHumidity.textContent = "-- %";
    return;
  }

  currentTemperature.textContent =
    formatNumber(latest.temperature) + " °C";

  currentHumidity.textContent =
    formatNumber(latest.humidity) + " %";

  console.log("[LATEST SENSOR READING]", latest);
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

  const times = Object.keys(dayData).sort();

  times.forEach(time => {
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
// UPDATE CHART
// =====================================================

function updateChart() {
  if (typeof Chart === "undefined") {
    console.error("[CHART] Chart.js is not loaded.");
    return;
  }

  const canvas = document.getElementById("sensorChart");

  if (!canvas) return;

  const date = historyDate
    ? historyDate.value
    : selectedDate;

  const readings = getReadingsForDate(date);

  const labels = readings.map(item => item.time);

  const temperatures = readings.map(
    item => item.temperature
  );

  const humidities = readings.map(
    item => item.humidity
  );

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
          borderWidth: 3,
          pointRadius: 4,
          borderColor: "#ec4899",
          backgroundColor: "rgba(236,72,153,0.10)"
        },

        {
          label: "Humidity (%)",
          data: humidities,
          yAxisID: "humidity",
          tension: 0.3,
          borderWidth: 3,
          pointRadius: 4,
          borderColor: "#7c3aed",
          backgroundColor: "rgba(124,58,237,0.10)"
        }
      ]
    },

    options: {
      responsive: true,
      maintainAspectRatio: false,

      animation: {
        duration: 300
      },

      interaction: {
        mode: "index",
        intersect: false
      },

      scales: {
        temperature: {
          type: "linear",
          position: "left",

          title: {
            display: true,
            text: "Temperature (°C)"
          }
        },

        humidity: {
          type: "linear",
          position: "right",

          title: {
            display: true,
            text: "Humidity (%)"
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
// UPDATE HISTORY TABLE
// =====================================================

function updateHistory() {
  if (!historyBody) return;

  const date = historyDate
    ? historyDate.value
    : selectedDate;

  const readings = getReadingsForDate(date);

  historyBody.innerHTML = "";

  if (recordCount) {
    recordCount.textContent =
      readings.length +
      (readings.length === 1 ? " record" : " records");
  }

  if (readings.length === 0) {
    const row = document.createElement("tr");
    const cell = document.createElement("td");

    cell.colSpan = 3;
    cell.textContent = "No sensor data available.";

    row.appendChild(cell);
    historyBody.appendChild(row);

    return;
  }

  readings.slice().reverse().forEach(reading => {
    const row = document.createElement("tr");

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
// UPDATE DASHBOARD
// =====================================================

function updateDashboard() {
  const dates = getDateList(allSensorData);

  if (dates.length === 0) {
    if (currentTemperature) {
      currentTemperature.textContent = "-- °C";
    }

    if (currentHumidity) {
      currentHumidity.textContent = "-- %";
    }

    if (historyBody) {
      historyBody.innerHTML =
        "<tr><td colspan='3'>No sensor data available.</td></tr>";
    }

    if (recordCount) {
      recordCount.textContent = "0 records";
    }

    updateChart();

    return;
  }

  if (!selectedDate || !dates.includes(selectedDate)) {
    selectedDate = dates[0];
  }

  populateDateSelect();
  updateCurrentReading();
  updateChart();
  updateHistory();
}

// =====================================================
// LISTEN TO SENSOR DATA
// =====================================================

function listenToSensorData() {
  const dataRef = ref(database, "ESP32_Data");

  console.log("[FIREBASE] Listening to /ESP32_Data");

  onValue(
    dataRef,

    snapshot => {
      allSensorData = snapshot.val() || {};

      console.log("[SENSOR DATA] Received.");

      updateDashboard();

      setStatus("Connected", true);
    },

    error => {
      console.error("[FIREBASE READ ERROR]", error);

      setStatus("Database Permission Error", false);
    }
  );
}

// =====================================================
// DATE CHANGE
// =====================================================

if (historyDate) {
  historyDate.addEventListener("change", function() {
    selectedDate = this.value;

    updateChart();
    updateHistory();
  });
}

// =====================================================
// SHOW / HIDE HISTORY
// =====================================================

if (toggleHistory && historyContent) {
  toggleHistory.addEventListener("click", function() {
    if (historyContent.classList.contains("hidden")) {
      historyContent.classList.remove("hidden");

      toggleHistory.textContent = "Hide History";

      updateHistory();
      updateChart();

    } else {
      historyContent.classList.add("hidden");

      toggleHistory.textContent = "Show History";
    }
  });
}

// =====================================================
// ENABLE / DISABLE RELAY BUTTONS
// =====================================================

function updateRelayButtons() {
  if (led1Button) {
    led1Button.disabled =
      !firebaseAuthenticated || relay1Pending;
  }

  if (led2Button) {
    led2Button.disabled =
      !firebaseAuthenticated || relay2Pending;
  }
}

// =====================================================
// RELAY DISPLAY
// =====================================================

function updateRelayDisplay() {
  if (led1Status) {
    led1Status.textContent =
      relay1State ? "ON" : "OFF";

    led1Status.classList.toggle(
      "is-on",
      relay1State
    );
  }

  if (led2Status) {
    led2Status.textContent =
      relay2State ? "ON" : "OFF";

    led2Status.classList.toggle(
      "is-on",
      relay2State
    );
  }

  if (led1Button) {
    led1Button.textContent =
      relay1State ? "Turn OFF" : "Turn ON";

    led1Button.classList.toggle(
      "is-on",
      relay1State
    );
  }

  if (led2Button) {
    led2Button.textContent =
      relay2State ? "Turn OFF" : "Turn ON";

    led2Button.classList.toggle(
      "is-on",
      relay2State
    );
  }

  updateRelayButtons();
}

// =====================================================
// LISTEN TO RELAY STATUS FROM FIREBASE
// =====================================================

function listenToRelayStatus() {
  console.log("[RELAY] Listening to Firebase Relay_Status.");

  const relay1Ref = ref(
    database,
    "Relay_Status/LED1"
  );

  const relay2Ref = ref(
    database,
    "Relay_Status/LED2"
  );

  onValue(
    relay1Ref,

    snapshot => {
      const value = snapshot.val();

      if (typeof value === "boolean") {
        relay1State = value;
        updateRelayDisplay();

        console.log("[RELAY 1 STATUS]", value);
      } else {
        console.warn(
          "[RELAY 1] Waiting for Boolean status."
        );
      }
    },

    error => {
      console.error(
        "[RELAY 1 STATUS ERROR]",
        error
      );
    }
  );

  onValue(
    relay2Ref,

    snapshot => {
      const value = snapshot.val();

      if (typeof value === "boolean") {
        relay2State = value;
        updateRelayDisplay();

        console.log("[RELAY 2 STATUS]", value);
      } else {
        console.warn(
          "[RELAY 2] Waiting for Boolean status."
        );
      }
    },

    error => {
      console.error(
        "[RELAY 2 STATUS ERROR]",
        error
      );
    }
  );
}

// =====================================================
// SEND RELAY COMMAND TO FIREBASE
// =====================================================

async function controlRelay(relayNumber) {
  if (!firebaseAuthenticated) {
    showRelayMessage(
      "Firebase is not authenticated.",
      true
    );

    return;
  }

  let path;
  let newState;

  if (relayNumber === 1) {
    if (relay1Pending) return;

    relay1Pending = true;

    path = "Relay_Control/LED1";
    newState = !relay1State;

  } else if (relayNumber === 2) {
    if (relay2Pending) return;

    relay2Pending = true;

    path = "Relay_Control/LED2";
    newState = !relay2State;

  } else {
    return;
  }

  updateRelayButtons();

  showRelayMessage(
    "Sending Relay " + relayNumber + " command..."
  );

  try {
    const commandRef = ref(database, path);

    await set(commandRef, newState);

    console.log(
      "[RELAY COMMAND SENT]",
      path,
      newState
    );

    showRelayMessage(
      "Relay " + relayNumber +
      " command sent: " +
      (newState ? "ON" : "OFF") +
      ". Waiting for ESP32..."
    );

  } catch (error) {
    console.error(
      "[RELAY COMMAND ERROR]",
      error
    );

    showRelayMessage(
      "Relay command failed: " + error.message,
      true
    );

  } finally {
    if (relayNumber === 1) {
      relay1Pending = false;
    } else {
      relay2Pending = false;
    }

    updateRelayButtons();
  }
}

// =====================================================
// RELAY BUTTON EVENTS
// =====================================================

if (led1Button) {
  led1Button.addEventListener("click", function() {
    controlRelay(1);
  });
}

if (led2Button) {
  led2Button.addEventListener("click", function() {
    controlRelay(2);
  });
}

// =====================================================
// FIREBASE AUTHENTICATION
// =====================================================

console.log("[FIREBASE] Connecting to Katherine Firebase...");

setStatus("Connecting...", false);

updateRelayDisplay();

onAuthStateChanged(
  auth,

  user => {
    if (user) {
      console.log(
        "[AUTH] User authenticated:",
        user.uid
      );

      firebaseAuthenticated = true;

      updateRelayButtons();

      showRelayMessage(
        "Firebase authenticated. Relay controls ready."
      );

      if (!listenersStarted) {
        listenersStarted = true;

        listenToSensorData();
        listenToRelayStatus();
      }

    } else {
      firebaseAuthenticated = false;

      updateRelayButtons();

      setStatus("Signing in...", false);

      console.log(
        "[AUTH] No authenticated user."
      );

      signInAnonymously(auth)
        .then(() => {
          console.log(
            "[AUTH] Anonymous sign-in successful."
          );
        })
        .catch(error => {
          console.error(
            "[AUTH ERROR]",
            error
          );

          setStatus("Authentication Failed", false);

          showRelayMessage(
            "Authentication failed: " + error.message,
            true
          );
        });
    }
  },

  error => {
    console.error(
      "[AUTH STATE ERROR]",
      error
    );

    setStatus("Authentication Error", false);
  }
);

// =====================================================
// SYSTEM READY
// =====================================================

console.log(
  "[SYSTEM] Katherine Firebase dashboard loaded."
);
