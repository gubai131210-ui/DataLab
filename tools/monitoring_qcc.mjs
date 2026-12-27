// Run the unmodified CRAN mqcc function under the R runtime installed in the
// separate verification directory. verify_monitoring.py checks the source hash.
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import { resolve } from "node:path";
import { pathToFileURL } from "node:url";

const require = createRequire(resolve("package.json"));
const { WebR } = await import(pathToFileURL(require.resolve("webr")).href);
const r = new WebR({ interactive: false });
const cases = JSON.parse(readFileSync(0, "utf-8"));
await r.init();
try {
    await r.evalRVoid(readFileSync("mqcc.R", "utf-8"));
    const result = { runtime: await r.evalRString("R.version.string"), cases: {} };
    for (const [id, item] of Object.entries(cases)) {
        const columns = item.rows[0].length;
        const data = item.rows.flat();
        await r.objs.globalEnv.bind("values", await new r.RDouble(data));
        const scores = await r.evalR(
            "d <- matrix(values, ncol=" + columns + ", byrow=TRUE)\n" +
            "m <- " + item.count + "\n" +
            "idx <- (m+1):nrow(d)\n" +
            "q <- mqcc(d[1:m,,drop=FALSE], type='T2.single', " +
            "newdata=d[idx,,drop=FALSE], newlabels=idx, pred.limits=TRUE, " +
            "confidence.level=" + (1 - item.alpha) + ", rules=NULL, plot=FALSE)\n" +
            "c(q$pred.limits[2], q$newstats)"
        );
        result.cases[id] = await scores.toArray();
    }
    process.stdout.write(JSON.stringify(result));
} finally {
    r.close();
}
