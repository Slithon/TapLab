package ua.uzh.taplab;

import android.app.*;
import android.content.*;
import android.hardware.biometrics.*;
import android.nfc.*;
import android.nfc.cardemulation.CardEmulation;
import android.os.*;
import android.view.*;
import android.widget.*;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.text.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import static ua.uzh.taplab.Wire.*;

public final class MainActivity extends Activity {
    static final int DARK=0xff102c3d,TEAL=0xff006e62,GRAY=0xff445d6b;
    Vault vault;
    LinearLayout root;
    TextView status,log,bytes,identity;
    RadioGroup format;
    EditText payload;
    CheckBox raw;
    NfcAdapter adapter;
    String id;
    Handler handler=new Handler(Looper.getMainLooper());
    CancellationSignal auth;
    int dp(int x){return Math.round(x*getResources().getDisplayMetrics().density);}
    GradientDrawable bg(int color){
        GradientDrawable d=new GradientDrawable();d.setColor(color);d.setCornerRadius(dp(14));return d;
    }
    LinearLayout box(){
        LinearLayout a=new LinearLayout(this);a.setOrientation(LinearLayout.VERTICAL);
        a.setPadding(dp(16),dp(14),dp(16),dp(14));return a;
    }
    LinearLayout card(){
        LinearLayout p=box();p.setBackground(bg(Color.WHITE));
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);params.bottomMargin=dp(14);
        root.addView(p,params);return p;
    }
    TextView label(LinearLayout p,String s,int size,int color){
        TextView t=new TextView(this);t.setText(s);t.setTextSize(size);t.setTextColor(color);
        t.setPadding(0,dp(4),0,dp(6));if(size>=19)t.setTypeface(Typeface.DEFAULT_BOLD);
        p.addView(t);return t;
    }
    EditText field(LinearLayout p,String hint,String s){
        EditText e=new EditText(this);e.setHint(hint);e.setText(s);e.setTextColor(DARK);
        e.setSaveEnabled(false);e.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        e.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        e.setTextSize(16);e.setTypeface(Typeface.MONOSPACE);p.addView(e);return e;
    }
    void button(LinearLayout p,String s,boolean primary,Runnable r){
        Button b=new Button(this);b.setAllCaps(false);b.setText(s);b.setTextSize(15);
        b.setTextColor(primary?Color.WHITE:TEAL);b.setBackground(bg(primary?TEAL:0xffe1f4ee));
        b.setOnClickListener(v->r.run());LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);
        lp.topMargin=dp(7);p.addView(b,lp);
    }
    void info(String s){Toast.makeText(this,s,Toast.LENGTH_LONG).show();}
    void error(Exception e){info(e instanceof IllegalArgumentException?e.getMessage():"Збій операції · "+e.getClass().getSimpleName());}
    void confirm(String title,Runnable yes){
        if(auth!=null)return;
        auth=new CancellationSignal();
        new BiometricPrompt.Builder(this).setTitle(title)
            .setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_STRONG|BiometricManager.Authenticators.DEVICE_CREDENTIAL)
            .build().authenticate(auth,getMainExecutor(),new BiometricPrompt.AuthenticationCallback(){
                @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result){
                    auth=null;if(!isFinishing()&&!isDestroyed())yes.run();
                }
                @Override public void onAuthenticationError(int code,CharSequence reason){auth=null;info(reason.toString());}
            });
    }
    boolean debug;
    TextView last,summary;
    Button unlock,lock,inviteButton,timerButton;
    int shownTicks=-1;
    ScrollView sc;
    long lastUpdate=-1;
    // This illustration deliberately has no "live" lock indicator.
    final class SafeIcon extends View {
        final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        SafeIcon(){super(MainActivity.this);setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);}
        @Override protected void onDraw(Canvas c){
            float a=getWidth()/88f;c.scale(a,a);
            p.setStyle(Paint.Style.FILL);p.setColor(0xff2c5261);
            c.drawRoundRect(4,10,84,78,14,14,p);
            p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(2.4f);
            p.setStrokeCap(Paint.Cap.ROUND);p.setColor(0xff91edcd);
            c.drawRoundRect(11,17,77,71,9,9,p);
            c.drawCircle(39,44,14,p);c.drawCircle(39,44,4,p);
            for(int i=0;i<3;i++){c.save();c.rotate(120*i,39,44);c.drawLine(39,40,39,30,p);c.restore();}
            c.drawLine(65,37,65,51,p);
        }
    }
    Button action(LinearLayout p,String text,boolean strong,Runnable run){
        button(p,text,strong,run);return (Button)p.getChildAt(p.getChildCount()-1);
    }
    LinearLayout row(LinearLayout p){
        LinearLayout r=new LinearLayout(this);r.setOrientation(LinearLayout.HORIZONTAL);r.setGravity(Gravity.CENTER_VERTICAL);
        p.addView(r,new LinearLayout.LayoutParams(-1,-2));return r;
    }
    void stretch(View v){v.setLayoutParams(new LinearLayout.LayoutParams(0,-2,1));}
    void clearSession(){TapService.stop("");TapService.trace="";}
    void select(String next){
        clearSession();id=next;vault.prefs.edit().putString("active",id).apply();home();
    }
    void refresh(){
        if(debug){
            identity.setText(id==null?"Без сейфа доступні RAW та локальні тести":vault.name(id)+"  ·  "+id+"\nЛічильник  "+vault.count(id));return;
        }
        if(id==null)return;
        long t=vault.prefs.getLong("time"+id,0);
        int saved=vault.prefs.getInt("state"+id,0);
        boolean paired=t!=0&&saved>=8;
        summary.setText(t!=0?Access.state(saved):"Очікує перевірки");
        last.setText(paired?"Остання відповідь · "+new java.text.SimpleDateFormat("dd.MM.yyyy, HH:mm:ss",Locale.getDefault()).format(new Date(t)):
                t==0?"Перевір стан через NFC, щоб завершити прив’язку.":"Вибери «Прив’язати сейф» і задай нову назву.");
        if(lock!=null){
            int role=vault.role(id);
            shownTicks=vault.durationTicks(id);
            timerButton.setVisibility(paired?View.VISIBLE:View.GONE);
            timerButton.setText(shownTicks==0?"Час відкриття":"Час відкриття · "+Access.duration(shownTicks));
            lock.setVisibility(paired&&role!=4?View.VISIBLE:View.GONE);
            unlock.setVisibility(paired&&role!=4?View.VISIBLE:View.GONE);
            inviteButton.setVisibility(paired&&(role==15||role==0)?View.VISIBLE:View.GONE);
        }
        lastUpdate=t;
    }
    private static final int PICK_TL2 = 704;
    private EditText pairingInput;
    private int pickGeneration;
    private void chooseCode(){
        Intent pick=new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType("text/plain").putExtra(Intent.EXTRA_LOCAL_ONLY,true);
        try{startActivityForResult(pick,PICK_TL2);}
        catch(ActivityNotFoundException e){info("Встав код вручну");}
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request!=PICK_TL2||result!=RESULT_OK||data==null||data.getData()==null||pairingInput==null)return;
        final android.net.Uri uri=data.getData();
        if(!"content".equals(uri.getScheme())){info("Вибери локальний TXT");return;}
        final EditText field=pairingInput;
        final int generation=++pickGeneration;
        field.setText("");
        new Thread(()->{
            byte[] raw=new byte[513];
            Access.Token parsed=null;
            try(java.io.InputStream in=getContentResolver().openInputStream(uri)){
                String code=PairingFile.read(in,raw);
                parsed=new Access.Token(code);
                final String ident=parsed.id;
                runOnUiThread(()->{
                    if(generation!=pickGeneration||field!=pairingInput||isDestroyed()||isFinishing())return;
                    field.setText(code);
                    info("Код завантажено · ID "+ident);
                });
            }catch(Exception err){
                runOnUiThread(()->{
                    if(generation==pickGeneration&&field==pairingInput)
                        info("Перевір файл. Потрібен TXT з одним кодом TL2.");
                });
            }finally{
                Arrays.fill(raw,(byte)0);
                if(parsed!=null)Arrays.fill(parsed.key,(byte)0);
            }
        }).start();
    }
    void legacyPair(){
        clearSession();
        LinearLayout p=box();
        label(p,"Як назвати сейф?",15,GRAY);
        EditText name=field(p,"Наприклад, Майстерня","");name.setFilters(new InputFilter[]{new InputFilter.LengthFilter(32)});
        label(p,"Код прив’язки",15,GRAY);
        EditText token=field(p,"TL2:…","");
        token.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        pairingInput=token;
        button(p,"Вибрати файл .txt",false,this::chooseCode);
        label(p,"Вибери персональний файл або встав код TL2. Після додавання натисни «Перевірити стан» біля сейфа.",14,GRAY);
        ScrollView content=new ScrollView(this);content.addView(p);
        AlertDialog d=new AlertDialog.Builder(this).setTitle("Імпорт старого ключа D3").setView(content)
            .setNegativeButton("Назад",null).setPositiveButton("Додати",null).create();
        d.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);d.show();
        d.setOnDismissListener(dialog->{pickGeneration++;pairingInput=null;token.setText("");});
        d.getButton(-1).setOnClickListener(v->{
            String nameText=name.getText().toString().trim();
            if(nameText.isEmpty()){name.setError("Введи назву");return;}
            for(String old:vault.ids())if(vault.name(old).equalsIgnoreCase(nameText)){name.setError("Обери іншу назву");return;}
            confirm("Додати сейф «"+nameText+"»",()->{
                Access.Token t=null;
                try{
                    t=new Access.Token(token.getText().toString());
                    vault.add(nameText,t.id,t.key);token.setText("");d.dismiss();select(t.id);
                }catch(Exception e){error(e);}finally{if(t!=null)Arrays.fill(t.key,(byte)0);}
            });
        });
    }
    AlertDialog setupDialog;
    void pair(){
        clearSession();
        if(!available()){info("Увімкни NFC на телефоні з HCE");return;}
        LinearLayout panel=box();
        label(panel,"Назва сейфа",15,GRAY);
        EditText name=field(panel,"Наприклад, Майстерня","");
        name.setFilters(new InputFilter[]{new InputFilter.LengthFilter(32)});
        label(panel,"Для першого телефона натисни # на сейфі й вибери вихід котушки. 1 — RELAY, 2 — MOSFET. Якщо власник уже є, попроси його дозволити додавання.",15,DARK);
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle("Прив’язати сейф")
            .setView(panel).setNegativeButton("Назад",null).setPositiveButton("Почати",null).create();
        dialog.show();
        dialog.getButton(-1).setOnClickListener(v->{
            String title=name.getText().toString().trim();
            if(title.isEmpty()){name.setError("Введи назву");return;}
            for(String old:vault.ids())if(vault.name(old).equalsIgnoreCase(title)){name.setError("Ця назва вже є");return;}
            dialog.dismiss();
            confirm("Новий ключ · "+title,()->showCode(title));
        });
    }
    void showCode(String title){
        String next;
        do{next=hex(random(4));}while(next.equals("00000000")||vault.ids().contains(next));
        final String ident=next;
        try{
            Session session=Enrollment.create(title,ident);
            LinearLayout panel=box();
            pairNumber=label(panel,"· · · · · ·",32,TEAL);
            pairNumber.setGravity(Gravity.CENTER);
            pairHelp=label(panel,"Дочекайся D7 PAIR READY на сейфі, приклади телефон і тримай його нерухомо.",16,DARK);
            ScrollView scroll=new ScrollView(this);scroll.addView(panel);
            AlertDialog d=new AlertDialog.Builder(this).setTitle("Прив’язка · "+title).setView(scroll)
                .setNegativeButton("Скасувати",(dlg,w)->TapService.stop("Скасовано. Якщо вже натиснув #, перевір стан.")).create();
            d.setCancelable(false);
            d.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE|WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            setupDialog=d;pairingId=ident;
            d.show();TapService.arm(session);
        }catch(Exception e){error(e);}
    }
    String pairingId;
    TextView pairNumber,pairHelp;
    void updatePairing(){
        Session s=TapService.pending;
        if(s==null||!s.enrolling){
            setupDialog.dismiss();setupDialog=null;
            String notice=TapService.notice;
            if(vault.ids().contains(pairingId))select(pairingId);
            TapService.notice=notice;pairingId=null;return;
        }
        if(s.pair.confirmed){
            pairNumber.setText("Запис…");
            pairHelp.setText(TapService.notice);
        }else if(s.pair.sas!=null){
            pairNumber.setText(s.pair.sas);
            pairHelp.setText(s.pair.role()+"\nЗвір усі 6 цифр з екраном сейфа. Якщо збігаються, натисни # на сейфі один раз. Якщо різні, натисни *. Тримай телефон до підтвердження.\n\n"+TapService.notice);
        }else if(s.started){
            pairHelp.setText("Сейф відповів. Узгоджуємо ключ. Не віддаляй телефон…");
        }
    }
    void invite(){
        new AlertDialog.Builder(this).setTitle("Додати телефон")
          .setMessage("Тільки власник може дозволити одне додавання. Підтвердь дозвіл і приклади телефон. Забери свій телефон. На D7 PAIR READY приклади новий телефон та звір цифри.")
          .setPositiveButton("Керування",(d,w)->control(Access.INVITE))
          .setNeutralButton("Лише стан",(d,w)->control(Access.VIEWER))
          .setNegativeButton("Назад",null).show();
    }
    void forget(){
        clearSession();
        String old=id;
        new AlertDialog.Builder(this).setTitle("Відв’язати «"+vault.name(old)+"»?")
            .setMessage("Ця дія видаляє ключ тільки з телефона. Якщо це єдиний ключ власника D7, для відновлення знадобиться повне перепрошивання з втратою всіх прив’язок.")
            .setNegativeButton("Назад",null).setPositiveButton("Відв’язати",(d,w)->confirm("Видалити ключ з телефона",()->{
                try{vault.delete(old);ArrayList<String> list=vault.ids();select(list.isEmpty()?null:list.get(0));}catch(Exception e){error(e);}
            })).show();
    }
    void timerSettings(){
        if(id==null||!vault.verified(id))return;
        if(TapService.pending!=null){info("Спершу заверши поточну передачу");return;}
        final boolean owner=vault.role(id)==15;
        int saved=vault.durationTicks(id);
        LinearLayout panel=box();
        label(panel,saved==0?"Значення ще не зчитане. Після прошивки діє 0,4 с.":
            "Останнє підтверджене значення · "+Access.duration(saved),15,GRAY);
        final SeekBar bar=new SeekBar(this);
        if(owner){
            final TextView number=label(panel,"",30,TEAL);
            number.setGravity(Gravity.CENTER);
            bar.setMax(Access.MAX_TICKS-1);
            bar.setProgress((saved==0?Access.DEFAULT_TICKS:saved)-1);
            panel.addView(bar,new LinearLayout.LayoutParams(-1,dp(48)));
            label(panel,"0,1–2,0 с  ·  крок 0,1 с",14,GRAY).setGravity(Gravity.CENTER);
            final TextView rest=label(panel,"",15,DARK);
            Runnable redraw=()->{
                int t=bar.getProgress()+1;
                number.setText(Access.duration(t));
                rest.setText("Пауза після імпульсу від "+Access.durationRest(t)+" с.");
            };
            bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
                public void onProgressChanged(SeekBar b,int v,boolean user){redraw.run();}
                public void onStartTrackingTouch(SeekBar b){}
                public void onStopTrackingTouch(SeekBar b){}
            });
            redraw.run();
            label(panel,"Для всіх телефонів цього сейфа. Після імпульсу плата вимкне вихід. Перед збільшенням перевір допустимий час і паузу для своєї котушки.",15,DARK);
        }else label(panel,"Змінювати час може тільки власник сейфа.",15,DARK);
        ScrollView scroll=new ScrollView(this);scroll.addView(panel);
        AlertDialog.Builder d=new AlertDialog.Builder(this).setTitle("Час відкриття").setView(scroll)
            .setNegativeButton("Назад",null)
            .setNeutralButton("Зчитати",(v,w)->control(Access.TIMER_GET));
        if(owner)d.setPositiveButton("Зберегти",(v,w)->{
            int ticks=bar.getProgress()+1;
            if(ticks<=Access.DEFAULT_TICKS){control(Access.TIMER_GET+ticks);return;}
            new AlertDialog.Builder(this).setTitle("Імпульс "+Access.duration(ticks))
                .setMessage("Котушка може перегрітися. Застосовуй цей час лише якщо паспорт котушки допускає його при напрузі стенда та паузі "+Access.durationRest(ticks)+" с.")
                .setNegativeButton("Скасувати",null)
                .setPositiveButton("Перевірив",(dialog,which)->control(Access.TIMER_GET+ticks)).show();
        });
        d.show();
    }
    void control(int cmd){
        if(id==null||(!vault.verified(id)&&cmd!=Access.STATUS))return;
        if(!available()){info("Увімкни NFC на телефоні з підтримкою HCE");return;}
        if(TapService.pending!=null){info("Спершу скасуй поточну передачу");return;}
        final String safe=id;
        confirm(Access.title(cmd)+" · "+vault.name(safe),()->{
            byte[] k=null;
            try{
                if(!safe.equals(id)||debug||!available())return;
                k=vault.key(safe);
                TapService.arm(new Session(k,safe,vault.reserve(safe),cmd));
                TapService.notice=Access.title(cmd)+" · приклади телефон до зчитувача";
            }catch(Exception e){error(e);}finally{if(k!=null)Arrays.fill(k,(byte)0);}
        });
    }
    void home(){
        clearSession();debug=false;root.removeAllViews();sc.scrollTo(0,0);log=null;
        unlock=null;lock=null;inviteButton=null;lastUpdate=-1;
        LinearLayout header=row(root);
        TextView brand=label(header,"Мої сейфи",26,DARK);stretch(brand);
        Button tools=action(header,"Налагодження",false,this::diagnostics);
        tools.setTextSize(13);tools.setPadding(dp(10),0,dp(10),0);
        tools.setLayoutParams(new LinearLayout.LayoutParams(-2,dp(44)));
        header.setPadding(0,0,0,dp(14));
        LinearLayout hero=card();hero.setBackground(bg(DARK));
        LinearLayout title=row(hero),left=new LinearLayout(this);left.setOrientation(LinearLayout.VERTICAL);
        title.addView(left);stretch(left);
        label(left,"TAPLAB  0.7.0    /    NFC",12,0xff85e6c5).setLetterSpacing(.10f);
        label(left,id==null?"Перший сейф":vault.name(id),23,Color.WHITE);
        title.addView(new SafeIcon(),new LinearLayout.LayoutParams(dp(88),dp(88)));
        summary=label(hero,id==null?"Прив’яжи сейф через NFC":"",20,0xffa2f5d3);
        last=label(hero,id==null?"Перший прив’язаний телефон стане власником. Для інших потрібен його дозвіл.":"",14,0xffd9e6ec);
        status=label(hero,"",15,Color.WHITE);status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_NONE);
        cancel=action(hero,"Скасувати передачу",false,()->TapService.stop("Скасовано. Якщо обмін уже почався, перевір стан."));
        cancel.setVisibility(View.GONE);
        if(id!=null){
            LinearLayout p=card();label(p,"Керування",19,DARK);
            unlock=action(p,"Відімкнути · імпульс",true,()->control(Access.OPEN));
            lock=action(p,"Замкнути · вимкнути вихід",false,()->control(Access.CLOSE));
            button(p,"Перевірити стан",false,()->control(Access.STATUS));
            timerButton=action(p,"Час відкриття",false,this::timerSettings);
            inviteButton=action(p,"Додати телефон · власник",false,this::invite);
            label(p,"Після імпульсу живлення вимикається автоматично. Шток повертає пружина. Геркон показує стан контакту. Перевір положення штока візуально.",14,GRAY);
            refresh();
        }
        LinearLayout list=card();
        if(id!=null){
            label(list,"Вибрати сейф",19,DARK);
            for(String item:vault.ids()){
                String mark=item.equals(id)?"✓  ":"";
                int role=vault.role(item);
                String suffix=!vault.verified(item)?"   ·   перевірити":role==4?" · лише стан":role==7?" · керування":role==15?" · власник":"";
                button(list,mark+vault.name(item)+suffix,item.equals(id),()->select(item));
            }
        }
        button(list,"＋  Прив’язати сейф",id==null,this::pair);
        if(id!=null){
            Button b=action(list,"Відв’язати вибраний сейф",false,this::forget);
            b.setTextColor(0xff963531);b.setBackgroundColor(Color.TRANSPARENT);
        }
        label(root,"Власник видає дозволи на нові телефони. Відв’язування видаляє лише локальний ключ.",14,GRAY);
        renderStatus();
    }
    byte[] data(){
        String s=payload.getText().toString();
        return format.getCheckedRadioButtonId()==2?hex(s):s.getBytes(StandardCharsets.UTF_8);
    }
    void preview(){
        try{int n=data().length;bytes.setText(n+" / 256 Б   ·   пакет "+(n+(raw.isChecked()?0:41))+" Б");}
        catch(Exception e){bytes.setText("Потрібні повні пари HEX");}
    }
    void send(boolean test){
        try{
            final byte[] msg=data();final boolean clear=raw.isChecked();
            if(msg.length==0||msg.length>256){info("Введи від 1 до 256 байтів");return;}
            if(!clear&&id==null){info("Вибери сейф або ввімкни RAW");return;}
            if(!test&&!available()){info("Перевір NFC та підтримку HCE");return;}
            final String who=id;
            TapService.stop("Підготовка");TapService.trace="";
            Runnable job=()->{
                byte[] k=null;
                try{
                    if(!clear)k=vault.key(who);
                    long n=clear?0:test?Math.addExact(vault.count(who),1):vault.reserve(who);
                    int user=clear?0:(int)Long.parseLong(who,16);
                    // Echo uses a separate ephemeral key, never a valid board command.
                    if(test&&!clear){Arrays.fill(k,(byte)0);k=random(32);}
                    Session s=(!clear&&!test)?new Session(k,who,n,msg):new Session(k,pack(k,user,n,msg));
                    if(test){
                        try{
                            byte[] response=Echo.simulate(s,k,false);
                            TapService.trace="ЕХО · локально · TX "+s.packet.length+" Б\n"+hex(s.packet)+"\n"+TapService.describe(response);
                            TapService.notice=Arrays.equals(response,msg)?"Ехо збігається · без NFC":"Помилка ехо";
                        }finally{s.destroy();}
                    }else TapService.arm(s);
                }catch(Exception e){error(e);TapService.stop("Надсилання скасовано");}
                finally{if(k!=null)Arrays.fill(k,(byte)0);refresh();}
            };
            if(test&&clear)job.run();else confirm(test?"Перевірити локально":clear?"Передати RAW без захисту":"Дозволити одну передачу NFC",job);
        }catch(Exception e){error(e);}
    }
    void laboratory(){
        LinearLayout p=box();
        label(p,"Тільки локальне ехо. Вводь лише тестовий ключ. Ключі сейфів та NFC не змінюються.",14,GRAY);
        label(p,"Тестовий секрет · 32 байти HEX",14,GRAY);
        EditText secret=field(p,"HEX",hex(new byte[32]));
        label(p,"ID · 4 байти HEX",14,GRAY);
        EditText uid=field(p,"ID","0000002A");
        label(p,"Лічильник · десяткове число",14,GRAY);
        EditText counter=field(p,"Лічильник","1");
        counter.setInputType(InputType.TYPE_CLASS_NUMBER);
        TextView result=label(p,"Використаємо поточне повідомлення у режимі AES-GCM.",14,DARK);
        result.setTypeface(Typeface.MONOSPACE);
        button(p,"Зашифрувати й повернути",true,()->{
            byte[] k=null;
            try{
                k=hex(secret.getText().toString());
                byte[] u=hex(uid.getText().toString());
                if(u.length!=4)throw new IllegalArgumentException("Потрібно 4 байти ID");
                long n=Long.parseLong(counter.getText().toString());
                Session s=new Session(k,pack(k,java.nio.ByteBuffer.wrap(u).getInt(),n,data()));
                try{byte[] response=Echo.simulate(s,k,false);
                    result.setText("TX · "+hex(s.packet)+"\n"+TapService.describe(response));}
                finally{s.destroy();}
            }catch(Exception e){error(e);}finally{if(k!=null)Arrays.fill(k,(byte)0);}
        });
        ScrollView scroll=new ScrollView(this);scroll.addView(p);
        AlertDialog d=new AlertDialog.Builder(this).setTitle("Тест ключа та лічильника").setView(scroll).setNegativeButton("Закрити",null).create();
        d.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);d.show();
    }
    boolean available(){return adapter!=null&&adapter.isEnabled()&&getPackageManager().hasSystemFeature("android.hardware.nfc.hce");}
    @Override protected void onCreate(Bundle saved){
        super.onCreate(saved);getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        getWindow().setStatusBarColor(DARK);vault=new Vault(this);adapter=NfcAdapter.getDefaultAdapter(this);
        id=vault.prefs.getString("active",null);if(!vault.ids().contains(id))id=null;
        sc=new ScrollView(this);sc.setBackgroundColor(0xffedf2f5);root=box();sc.addView(root);setContentView(sc);
        if(id==null&&!vault.ids().isEmpty())id=vault.ids().get(0);
        home();
    }
    void diagnostics(){
        clearSession();debug=true;root.removeAllViews();sc.scrollTo(0,0);
        button(root,"←  Мої сейфи",false,this::home);
        LinearLayout top=card();top.setBackground(bg(DARK));label(top,"Налагодження",25,Color.WHITE);
        status=label(top,"",15,0xffa6f5da);
        LinearLayout p=card();label(p,"Повідомлення для D7",20,DARK);
        label(p,"З прив’язаним сейфом використовуй AES-GCM. Зашифровані дані повертаються як ехо. RAW доступний для тесту HELLO.",14,GRAY);
        format=new RadioGroup(this);format.setOrientation(LinearLayout.HORIZONTAL);p.addView(format);
        for(int i=1;i<=2;i++){RadioButton b=new RadioButton(this);b.setId(i);b.setText(i==1?"Текст UTF-8    ":"HEX");format.addView(b);}format.check(1);
        payload=field(p,"Введи повідомлення","HELLO");
        payload.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_FLAG_MULTI_LINE|InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        payload.setMinLines(2);payload.setMaxLines(6);payload.setFilters(new InputFilter[]{new InputFilter.LengthFilter(1024)});
        bytes=label(p,"",14,GRAY);raw=new CheckBox(this);raw.setText("RAW · відкриті дані без перевірки");p.addView(raw);
        format.setOnCheckedChangeListener((g,i)->preview());raw.setOnCheckedChangeListener((b,on)->preview());
        payload.addTextChangedListener(new TextWatcher(){public void beforeTextChanged(CharSequence s,int a,int b,int c){}
            public void onTextChanged(CharSequence s,int a,int b,int c){preview();} public void afterTextChanged(Editable e){}});
        raw.setChecked(id==null);preview();identity=label(p,"",15,DARK);refresh();

        button(p,"Підготувати NFC на 30 с",true,()->send(false));
        button(p,"Скасувати передачу",false,()->TapService.stop("Скасовано"));
        label(p,"Передається знімок даних на момент підтвердження. Тримай цей екран відкритим.",13,GRAY);
        LinearLayout dev=card();label(dev,"Перевірка та журнал",20,DARK);
        label(dev,"AID   F0010203040506\nЛокальне ехо імітує плату, використовує тимчасовий ключ і не змінює лічильник.",14,GRAY);
        button(dev,"Локальне ехо",false,()->send(true));
        button(dev,"Тестовий ключ і лічильник",false,this::laboratory);
        button(dev,"Приклад HEX · 00 FF 41 42",false,()->{format.check(2);payload.setText("00 FF 41 42");});
        log=label(dev,"",14,DARK);log.setTypeface(Typeface.MONOSPACE);
        button(dev,"Очистити журнал",false,()->TapService.trace="");
        button(dev,"Імпорт старого ключа D3",false,this::legacyPair);
        renderStatus();
    }
    Button cancel;
    void renderStatus(){
        if(setupDialog!=null)updatePairing();
        boolean busy=TapService.pending!=null;
        long seconds=Math.max(0,(TapService.until-SystemClock.elapsedRealtime()+999)/1000);
        String txt=TapService.notice;
        if(txt.isEmpty())txt=available()?"NFC увімкнено":"NFC вимкнено або HCE недоступний";
        status.setText(txt+(busy?"   ·   "+seconds+" с":""));
        if(debug){if(!log.getText().toString().equals(TapService.trace))log.setText(TapService.trace);}
        else{
            cancel.setVisibility(busy?View.VISIBLE:View.GONE);
            if(id!=null&&(lastUpdate!=vault.prefs.getLong("time"+id,0)||shownTicks!=vault.durationTicks(id)))refresh();
        }
    }
    Runnable tick=new Runnable(){public void run(){renderStatus();handler.postDelayed(this,450);}};
    @Override public void onBackPressed(){if(debug)home();else super.onBackPressed();}
    @Override protected void onResume(){super.onResume();handler.post(tick);
        if(available())try{CardEmulation.getInstance(adapter).setPreferredService(this,new ComponentName(this,TapService.class));}catch(RuntimeException ignored){}
    }
    @Override protected void onPause(){handler.removeCallbacks(tick);super.onPause();}
    @Override protected void onStop(){super.onStop();if(setupDialog!=null){setupDialog.dismiss();setupDialog=null;}if(TapService.pending!=null)TapService.stop("Програму згорнуто");TapService.trace="";}
    @Override protected void onDestroy(){if(auth!=null)auth.cancel();super.onDestroy();}
}
