import { registerHooks } from "node:module";
import { pathToFileURL } from "node:url";
// webR 0.6.1 asks Node to import a resolved Windows drive path in its worker.
if (process.platform === "win32") {
    registerHooks({
        resolve(specifier, context, next) {
            return next(context.conditions.includes("import") && /^[A-Za-z]:[\\/]/.test(specifier)
                ? pathToFileURL(specifier).href : specifier, context);
        }
    });
}
