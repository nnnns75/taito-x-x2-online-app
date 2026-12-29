import { startComfort } from "@/lib/comfort";
import { StrictMode } from "react";
import { createRoot } from "react-dom/client";
import { QueryClientProvider } from "@tanstack/react-query";
import "@/index.css";
import "@/i18n";
import { App } from "@/App";
import { Toaster, TooltipProvider } from "@/components/ui";
import { queryClient } from "@/lib";
import { applyLayout, applySkin, storedLayout, storedSkin } from "@/stores/ui";

document.documentElement.classList.add("dark");
applySkin(storedSkin());
applyLayout(storedLayout());
startComfort();

createRoot(document.getElementById("root")!).render(
  <StrictMode>
    <QueryClientProvider client={queryClient}>
      <TooltipProvider>
        <App />
        <Toaster position="bottom-right" richColors />
      </TooltipProvider>
    </QueryClientProvider>
  </StrictMode>,
);
