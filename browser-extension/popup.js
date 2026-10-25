const ui = {
  statusPill: document.getElementById("status-pill"),
  enabled: document.getElementById("enabled")
};

function send(type, payload) {
  return new Promise((resolve) => {
    chrome.runtime.sendMessage({ type, ...payload }, (response) => {
      if (chrome.runtime.lastError) {
        resolve({
          __runtimeError: chrome.runtime.lastError.message || "background-unavailable"
        });
        return;
      }

      resolve(response || null);
    });
  });
}

function buildSettingsFromUI() {
  return {
    enabled: !!ui.enabled.checked
  };
}

function renderStatus(runtimeStatus) {
  const errorText = runtimeStatus.lastError || "None";

  ui.statusPill.classList.remove("connected", "waiting", "disconnected");

  if (runtimeStatus.connectionState === "connected" && runtimeStatus.lastSendOk) {
    ui.statusPill.textContent = "Connected";
    ui.statusPill.classList.add("connected");
    return;
  }

  if (runtimeStatus.registrationState === "not-registered" || runtimeStatus.registrationState === "blocked") {
    ui.statusPill.textContent = "Host Missing";
    ui.statusPill.classList.add("disconnected");
    return;
  }

  if (runtimeStatus.lastSendResult === "app-not-running") {
    ui.statusPill.textContent = "App Offline";
    ui.statusPill.classList.add("disconnected");
    return;
  }

  if (runtimeStatus.connectionState === "connecting") {
    ui.statusPill.textContent = "Connecting";
    ui.statusPill.classList.add("waiting");
    return;
  }

  if (errorText !== "None") {
    ui.statusPill.textContent = "Disconnected";
    ui.statusPill.classList.add("disconnected");
    return;
  }

  ui.statusPill.textContent = "Waiting";
  ui.statusPill.classList.add("waiting");
}

function render(state) {
  if (!state) return;

  const settings = state.settings || {};
  ui.enabled.checked = settings.enabled !== false;
  renderStatus(state.runtimeStatus || {});
}

function buildUnavailableState(errorMessage) {
  return {
    settings: buildSettingsFromUI(),
    runtimeStatus: {
      registrationState: "unknown",
      connectionState: "disconnected",
      lastSendResult: "popup-request-failed",
      lastSendOk: false,
      lastSendAt: 0,
      lastError: errorMessage || "background-unavailable"
    }
  };
}

async function refresh() {
  const state = await send("lrp-popup-get-state");
  if (state && state.__runtimeError) {
    render(buildUnavailableState(state.__runtimeError));
    return;
  }

  render(state);
}

async function persist() {
  const state = await send("lrp-popup-set-settings", {
    settings: buildSettingsFromUI()
  });
  if (state && state.__runtimeError) {
    render(buildUnavailableState(state.__runtimeError));
    return;
  }

  render(state);
}

ui.enabled.addEventListener("change", persist);

void refresh();
setInterval(() => {
  void refresh();
}, 2000);
