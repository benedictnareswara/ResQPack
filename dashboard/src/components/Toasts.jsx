import { useCallback, useEffect, useState } from "react";
import Icon from "./Icon.jsx";

const EXIT_MS = 200;

// type: "crash" is the alarm variant; "success" and "warn" are status messages.
function Toast({ toast, onDismiss }) {
  const [visible, setVisible] = useState(false);
  const [hiding, setHiding] = useState(false);
  const dismiss = useCallback(() => setHiding(true), []);

  useEffect(() => {
    const show = setTimeout(() => setVisible(true), 30);
    const expire = setTimeout(dismiss, toast.duration);
    return () => {
      clearTimeout(show);
      clearTimeout(expire);
    };
  }, [dismiss, toast.duration]);

  useEffect(() => {
    if (!hiding) return undefined;
    const remove = setTimeout(() => onDismiss(toast.id), EXIT_MS);
    return () => clearTimeout(remove);
  }, [hiding, onDismiss, toast.id]);

  return (
    // A crash is announced by the page's own live region, so its toast stays silent.
    <div
      className={`toast ${toast.type} ${visible && !hiding ? "show" : ""}`}
      role={toast.type === "crash" ? undefined : "status"}
    >
      <span className="toast-dot"></span>
      <div className="toast-body">
        <div className="toast-title">{toast.title}</div>
        {/* JSX children, never HTML: the device ID comes off a public broker. */}
        <div className="toast-message">
          {toast.deviceId && (
            <>
              Device <span>{toast.deviceId}</span>,{" "}
            </>
          )}
          {toast.detail}
        </div>
      </div>
      <button className="toast-close" onClick={dismiss} aria-label="Dismiss notification">
        <Icon name="close" size={14} />
      </button>
    </div>
  );
}

export default function Toasts({ toasts, onDismiss }) {
  return (
    <div className="toast-container">
      {toasts.map((toast) => (
        <Toast key={toast.id} toast={toast} onDismiss={onDismiss} />
      ))}
    </div>
  );
}
