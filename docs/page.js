// SAROO Link's project pages (index.html, privacy.html): the language, kept as the siblings keep it, with
// lang/<code>.json laid over the English the pages are written in; and the marks of what was checked.
var LANGUAGES={en:"English",pt:"Português"},LANGUAGE="en",TEXTS={};
// The language: ?lang=, else the one chosen here before, else the browser's, else English.
(function(){
  var root=document.documentElement;
  try{var q=new URLSearchParams(location.search).get("lang"),s=localStorage.getItem("lang");
    LANGUAGE=LANGUAGES[q]?q:LANGUAGES[s]?s:(navigator.languages||[navigator.language||"en"]).map(function(l){return l.toLowerCase().slice(0,2)}).filter(function(l){return LANGUAGES[l]})[0]||"en"}catch(e){}
  // A language of the page's own is not for the browser to translate again.
  if(LANGUAGE!=="en"){root.lang={pt:"pt-BR"}[LANGUAGE]||LANGUAGE;root.setAttribute("translate","no");root.classList.add("wait")}
})();
// A text made by the page's script: the translation, or the English given.
function text(key,english){return TEXTS[key]||english}
// The marks: every [data-st="name"] shows the state STATUS gives that name (index.html holds STATUS).
var MARKS={ok:"checked on a console",part:"partly checked",built:"built, not on a console yet",wip:"in progress"};
function marks(){
  document.querySelectorAll("[data-st]").forEach(function(e){
    var s=(window.STATUS||{})[e.dataset.st];if(!MARKS[s])s="wip";
    e.innerHTML='<i class="lamp '+s+'"></i>'+text("st_"+s,MARKS[s]);
  });
}
document.addEventListener("DOMContentLoaded",function(){
  var root=document.documentElement,btn=document.getElementById("lang"),other=LANGUAGE==="pt"?"en":"pt";
  // Two languages: one key that says the other, as on the Link's own page.
  btn.textContent=other.toUpperCase();btn.setAttribute("aria-label",LANGUAGES[other]);btn.hidden=false;
  btn.onclick=function(){try{localStorage.setItem("lang",other)}catch(e){}if(location.search)location.search="";else location.reload()};
  marks();
  function done(){root.classList.remove("wait")}
  if(LANGUAGE==="en")return;
  // Pictures with words in them: English ones, and Portuguese ones under img/pt/.
  document.querySelectorAll("img[data-l10n]").forEach(function(i){i.src=i.getAttribute("src").replace("img/","img/"+LANGUAGE+"/")});
  setTimeout(done,2500);
  fetch("lang/"+LANGUAGE+".json").then(function(r){return r.json()}).then(function(t){
    TEXTS=t;
    document.querySelectorAll("[data-i]").forEach(function(e){var v=t[e.dataset.i];if(v)e.innerHTML=v});
    document.querySelectorAll("[data-i-alt]").forEach(function(e){var v=t[e.dataset.iAlt];if(v)e.alt=v});
    document.querySelectorAll("[data-i-by]").forEach(function(e){var v=t[e.dataset.iBy];if(v)e.dataset.by=v});
    var d=document.querySelector('meta[name="description"]');if(d&&t.meta_description)d.content=t.meta_description;
    marks();window.dispatchEvent(new Event("texts"));done();
  }).catch(done);
});
