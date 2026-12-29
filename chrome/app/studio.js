import {mount} from "../pages/studio/index.js";

mount(new URLSearchParams(location.search).get("tab"));
