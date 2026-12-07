import DefaultTheme from "vitepress/theme-without-fonts";
import SiteLayout from "./SiteLayout.vue";
import "../../editor/captain-face.css";
import "./site.css";

export default { extends: DefaultTheme, Layout: SiteLayout };
